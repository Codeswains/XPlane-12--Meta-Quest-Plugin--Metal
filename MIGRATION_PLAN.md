# Apple Silicon VR Streaming Migration Plan

This document tracks the migration from the current OpenGL/JPEG/HTTP prototype toward a usable Apple Silicon streaming path for X-Plane 12+ and Meta Quest headsets.

## Current Assessment

The current plugin is a practical prototype, but the runtime architecture is not suitable for comfortable VR yet.

Current flow:

```text
Quest app / server
  -> plugin polls /get_camera over HTTP
  -> plugin writes X-Plane pilot-head datarefs
  -> plugin captures pixels with OpenGL glReadPixels/PBOs
  -> CPU encodes JPEG with TurboJPEG
  -> plugin uploads each frame over HTTP POST
  -> Quest displays the returned image
```

Primary likely causes of slow, jittery headset output:

- X-Plane or plugin may be running under Rosetta if any required binary is Intel-only.
- Camera pose is fetched synchronously over HTTP instead of streamed continuously.
- Image frames are uploaded with one HTTP POST per frame.
- JPEG is used as a per-frame video format.
- CPU readback from the OpenGL plugin bridge may stall under X-Plane's Metal renderer.
- Pose updates, frame capture, encoding, and upload are too tightly coupled.

Laminar does not currently expose a public SDK API for native Metal frame or swapchain handoff. The SDK remains OpenGL-facing for plugin drawing/capture. Relevant references:

- Plugin SDK documents: https://developer.x-plane.com/sdk/plugin-sdk-documents/
- XPLMDisplay: https://developer.x-plane.com/sdk/XPLMDisplay/
- OpenGL drawing guidance: https://developer.x-plane.com/article/plugin-guidance-for-opengl-drawing/
- X-Plane 11.50 Vulkan/Metal compatibility guide: https://developer.x-plane.com/article/plugin-compatibility-guide-for-x-plane-11-50/

## Design Goal

Target architecture:

```text
Quest pose stream
  -> latest-pose buffer
  -> XPLM pilot-head datarefs

X-Plane rendered frame
  -> capture
  -> latest-frame buffer
  -> encoder
  -> persistent transport
  -> Quest display
```

Important principle: newest data wins. Drop stale poses and stale frames instead of queueing latency.

## What To Keep

Keep and improve:

- XPLM lifecycle entry points in `MyVR_Plugin.cpp`.
- Camera/pilot-head dataref control in `CameraControl.cpp`.
- Plane-specific pilot-seat offset handling.
- Basic diagnostics and menu/settings UI.
- Queue abstractions, but adjust them for latest-frame behavior where appropriate.
- Regression tests for encoders and queue behavior.

## What To Replace

Replace or substantially redesign:

- HTTP polling for `/get_camera`.
- HTTP POST per image frame.
- JPEG as the main VR video transport format.
- Any blocking network operation on the X-Plane flight loop or draw callback path.
- Any capture path that waits for GPU readback instead of skipping unavailable frames.

## Phase 0: Verify Native Apple Silicon

Goal: ensure the baseline is not accidentally running through Rosetta.

Checklist:

- Confirm X-Plane process shows `Kind: Apple` in Activity Monitor.
- Build the plugin as `arm64` for macOS.
- Verify linked dependencies have arm64 slices:
  - `libcurl`
  - `libturbojpeg`
  - any ADB/helper dependencies
- Use `file <binary>` or `lipo -info <binary>` to inspect binaries.
- Log plugin architecture at startup if practical.

Exit criteria:

- X-Plane loads the plugin without forcing Rosetta.
- Plugin and dependencies are confirmed arm64-native.

## Phase 1: Decouple Pose Input From Frame Output

Goal: remove camera-pose fetch latency from the render/capture loop.

Recommended change:

- Replace `/get_camera` polling with a continuous pose receiver.
- Prefer UDP or a persistent socket for first implementation.
- Store only the newest `CameraTarget` in an atomic or mutex-protected latest-pose slot.
- The flight loop reads the newest pose and applies it without waiting for network I/O.

Suggested flow:

```text
network thread receives pose packet
  -> parse CameraTarget
  -> overwrite latest_pose

flight loop
  -> read latest_pose if available
  -> apply pilot-head datarefs
```

Exit criteria:

- Flight loop never blocks on pose input.
- Head pose can continue updating even when image capture/upload is disabled.
- Diagnostics can report pose packet rate and age of latest pose.

## Phase 2: Make Frame Capture Drop-Friendly

Goal: never stall X-Plane waiting for pixel readback.

Current code already uses OpenGL PBOs, but `glMapBuffer()` can still stall.

Recommended change:

- Treat capture as opportunistic.
- If a previous PBO is not ready, skip the frame.
- Consider `glFenceSync` / `glClientWaitSync(..., timeout=0)` to test readiness before mapping.
- Consider `glMapBufferRange` instead of `glMapBuffer` when appropriate.
- Keep capture resolution capped; full window capture is not required for early testing.

Initial test targets:

- 1280x720 or lower
- 15 FPS
- central crop only
- latest-frame-only queue

Exit criteria:

- Capture never blocks the draw callback noticeably.
- Frame skips are logged as skips, not queued latency.
- X-Plane remains smooth with capture enabled, even if headset video is imperfect.

## Phase 3: Replace HTTP Frame Upload

Goal: remove one-request-per-frame transport overhead.

Short-term options:

- UDP datagrams for compressed frame chunks.
- Persistent TCP/WebSocket if simpler to integrate with the current Quest app.
- WebRTC if the project is ready for a larger transport dependency.

Recommended first step:

- Add a persistent transport abstraction:

```cpp
class FrameTransport {
public:
    bool Start();
    void Stop();
    bool SendFrame(const EncodedImage& image);
};
```

- Keep HTTP upload behind the same interface as a fallback.
- Make transport latest-frame-oriented. If transport is busy, drop the pending frame.

Exit criteria:

- No `curl_easy_perform()` in the frame path.
- Transport thread owns network I/O.
- Upload/capture queues cannot grow unbounded latency.

## Phase 4: Reduce JPEG Cost While VideoToolbox Is Pending

Goal: make the current screenshot feedback loop tolerable enough for iteration.

Recommended changes:

- Lower default JPEG quality from 90 to a test range around 50-70.
- Use chroma subsampling such as `TJSAMP_420` instead of `TJSAMP_444`.
- Cap frame dimensions.
- Add UI/settings for:
  - target FPS
  - JPEG quality
  - capture width/height or scale
  - transport mode
- Log encode time and payload size.

Exit criteria:

- Encode time and payload size are visible in logs.
- User can trade quality for latency without rebuilding.
- The app behaves better at low quality/resolution before deeper architecture work.

## Phase 5: Add Hardware Video Encoding

Goal: move from image streaming to video streaming.

Preferred Apple Silicon encoder path:

- VideoToolbox H.264 first for broad Quest compatibility.
- HEVC later if latency/quality tradeoffs are better.

Relevant Apple APIs:

- `VTCompressionSessionCreate`
- `VTCompressionSessionEncodeFrame`
- `CVPixelBufferRef`
- `CVPixelBufferPool`
- `IOSurfaceRef`
- `CVMetalTextureCacheCreate`

Important constraint:

- X-Plane does not provide a Metal texture handoff through the public SDK, so plugin-side VideoToolbox may still require CPU pixel data unless capture is moved outside the plugin.

Two implementation paths:

- Plugin-only: OpenGL readback -> CPU pixel buffer -> VideoToolbox.
- Companion app: ScreenCaptureKit -> `CVPixelBuffer` -> VideoToolbox.

Exit criteria:

- Quest receives a real video stream, not individual JPEGs.
- Encoder is configured for realtime/low-latency behavior.
- Stale encoded frames are dropped rather than delivered late.

## Phase 6: Consider Companion macOS Capture App

Goal: avoid depending on X-Plane's OpenGL plugin bridge for rendered-frame capture.

Use this path if plugin-side OpenGL readback remains too slow or unreliable under Metal.

Companion app responsibilities:

- Capture the X-Plane window using ScreenCaptureKit.
- Encode with VideoToolbox.
- Stream to Quest.
- Optionally coordinate with the plugin over localhost.

Plugin responsibilities in this model:

- Receive or forward Quest pose.
- Apply XPLM pilot-head datarefs.
- Provide status/settings.

Tradeoffs:

- Better Apple Silicon capture/encode path.
- Requires macOS Screen Recording permission.
- More packaging and process coordination.
- Harder initial setup, but likely better long-term performance.

Exit criteria:

- X-Plane plugin no longer performs frame readback.
- Companion app captures and streams the X-Plane window at stable latency.

## Camera-Control Strategy

Default recommendation:

- Continue using pilot-head datarefs for cockpit VR head pose:
  - `sim/graphics/view/pilots_head_x`
  - `sim/graphics/view/pilots_head_y`
  - `sim/graphics/view/pilots_head_z`
  - `sim/graphics/view/pilots_head_psi`
  - `sim/graphics/view/pilots_head_the`
  - `sim/graphics/view/pilots_head_phi`

Use `XPLMControlCamera` only if the project needs full plugin ownership of the camera independent of X-Plane's normal cockpit/pilot view behavior.

For this project, pilot-head datarefs are probably the better fit.

## Metrics To Add

Add these logs/counters before major rewrites so improvements are measurable:

- Pose packets received per second.
- Latest pose age in milliseconds.
- Capture attempts, captures completed, captures skipped.
- GPU readback/map time.
- Encode time.
- Encoded payload size.
- Transport send time.
- Frames dropped by each queue.
- End-to-end estimate if the Quest app can echo timestamps.

## Suggested Work Order

1. Verify native arm64 execution.
2. Add timing metrics around current capture, encode, and upload.
3. Lower JPEG cost and add resolution/FPS settings.
4. Replace camera polling with continuous pose input.
5. Replace HTTP frame upload with persistent transport.
6. Make capture strictly non-blocking/drop-friendly.
7. Add VideoToolbox encoding.
8. Reassess whether plugin-side capture is good enough.
9. If not, move capture/encode/transport to a companion macOS app.

## Future Session Prompt

Use this prompt in a new chat session:

```text
Please read MIGRATION_PLAN.md and the current repo state. Continue the Apple Silicon VR streaming migration for the X-Plane 12 Meta Quest plugin. Preserve existing user changes, keep edits scoped, and prioritize the next unfinished phase with tests or instrumentation where practical.
```


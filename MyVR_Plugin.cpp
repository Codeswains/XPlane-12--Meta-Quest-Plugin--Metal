/*
 
 This plugin pull the server camera position and then moves the camera to that position,
 Then it takes a screenshot and uploads it to the server,
 
 We want really fast speed and low latency.

 */
// ============================================================================
#include "XPLMMap.h"
#include "XPLMGraphics.h"
#include "XPLMUtilities.h"
#include "XPLMNavigation.h"
#include "XPLMPlanes.h"
#include "XPLMPlugin.h"
#include "XPLMDataAccess.h"
#include "XPLMProcessing.h"
#include "XPLMDisplay.h"
#include "XPLMCamera.h"
#include "CameraControl.h"
#include "EncodingQueue.h"
#include "Helpers/AdbHandler.h"
#include "Helpers/Analytics.h"
#include "Helpers/ImageEncoding.h"
#include "LogBuffer.h"
#include "ScreenCapture.h"
#include "SpecificPlaneHandling.h"
#include "UploadQueue.h"
#include "Helpers/SettingsUI.h"
#include "Helpers/UI_Menu.h"
#include "Utils.h"
// ============================================================================
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <array>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <ctime>

#include <curl/curl.h>
#include <turbojpeg.h>

// ============================================================================
namespace vr_image_client
{
constexpr const char *kPluginName = "VR for Mac";
constexpr const char *kPluginSignature = "com.vr.vr_for_mac";
constexpr const char *kPluginDescription =
    "VR support for MacOS";

constexpr const char *kGetCameraEndpoint = "/get_camera";
constexpr const char *kUploadImageEndpoint = "/upload_image";
constexpr const char *kSendFovEndpoint = "/send_fov";

constexpr float kMaxFPS = 20.0f;
constexpr float kMinTimeBetweenFramesInSec = 1/kMaxFPS;
constexpr float kTimeToRequestSec = 0.001f;
// We calculated that by average an upload takes 68ms so 100ms timeout should be fine.
constexpr long kHttpTimeoutMs = 100;// 100
constexpr long kUploadTimeoutMs = 100;// 100
constexpr long kSendFovTimeoutMs = 2000;

constexpr std::size_t kUploadQueueMax = 8;
constexpr std::size_t kEncoderQueueMax = 8;
constexpr std::size_t kEncodingWorkerCount = 2;
constexpr bool USE_PILOT_HEAD_DATAREF_ORIENTATION = false;
constexpr bool SMART_VR_FRAME_RATE = true;
constexpr float kGoCloserOffsetMeters = 0.25f;
constexpr int kDefaultJpegQuality = 90;
constexpr int kThrottleFrameStep = 2;
constexpr int kThrottleRecoveryStep = 1;
constexpr int kMaxUploadThrottleFrames = 30;
constexpr bool SEND_RAW_IMAGES = false;
constexpr bool SAVE_FIRST_SCREEN_CAPTURE = false;
constexpr const char *kFirstImageDumpPath = "first_img.jpg";
constexpr const char *kGoCloserCommandId = "MVR/temp_get_closer";
constexpr const char *kGoCloserCommandDescription = "MVR Temp Get Closer";

constexpr int kLogBufferSize = 1024;
constexpr float kStatsLogIntervalSec = 60.0f;

enum class CaptureState
{
    Idle,
    Settle,
    Capture
};

struct CurlGlobal
{
    CurlGlobal()
    {
        initialized = (curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK);
    }

    ~CurlGlobal()
    {
        if (initialized)
        {
            curl_global_cleanup();
        }
    }

    bool initialized{false};
};

static CurlGlobal gCurlGlobal;

// ----------------------------------------------------------------------------
class VRImageClient
{
public:
    VRImageClient()
        : upload_queue_(kUploadQueueMax),
          encoder_queue_(kEncoderQueueMax, kEncodingWorkerCount),
          camera_control_(USE_PILOT_HEAD_DATAREF_ORIENTATION),
          screen_capture_([this](const std::string &line) {
              std::string message(line);
              if (message.empty() || message.back() != '\n')
              {
                  message.push_back('\n');
              }
              log_buffer_.Push(message);
          }),
          settings_ui_(
              [this](const std::string &line) { Log("%s", line.c_str()); },
              [this](int quality, SettingsUI::Action action) { ApplyJpegQuality(quality, action); },
              [this]() { return GetJpegQuality(); })
    {
        InitializePluginLog();
        InitializeServerBaseUrl();
        default_view_command_ = XPLMFindCommand("sim/view/default_view");
        if (default_view_command_ == nullptr)
        {
            WriteToPluginLog("[VR_for_Mac] Warning: default view command not found; F5 reset disabled.\n");
        }
        camera_control_ready_ = camera_control_.InitializeDataRefs();
        if (!camera_control_ready_)
        {
            WriteToPluginLog("[VR_for_Mac] Camera control initialization failed; plugin disabled.\n");
        }
        screen_capture_.InitializeDataRefs();
        encoder_queue_.SetEncoder([this](RawFrame frame) {
            EncodeAndSubmit(std::move(frame));
        });
        upload_queue_.SetUploader([this](const EncodedImage &payload) {
            PostImage(payload);
        });
        upload_queue_.SetDropCallback([this]() {
            OnUploadQueueDrop();
        });

        UpdatePilotSeatOffsetFromAircraft();
    }

    int PluginStart(char *out_name, char *out_sig, char *out_desc)
    {
        std::snprintf(out_name, 256, "%s", kPluginName);
        std::snprintf(out_sig, 256, "%s", kPluginSignature);
        std::snprintf(out_desc, 256, "%s", kPluginDescription);

        if (!gCurlGlobal.initialized)
        {
            WriteToPluginLog("[VR_for_Mac] curl initialization failed; plugin disabled.\n");
            return 0;
        }
        Analytics::Initialize();
        ui_menu_.Initialize();
        ui_menu_.SetSettingsUi(&settings_ui_);
        settings_ui_.SyncQuality(GetJpegQuality());
        RegisterCommands();
        return 1;
    }

    void PluginStop()
    {
        // Ensure clean shutdown path.
        StopPolling();
        log_buffer_.Flush();
        settings_ui_.OnPluginDisable();
        ui_menu_.Shutdown();
        UnregisterCommands();
    }

    int PluginEnable()
    {
        if (!gCurlGlobal.initialized)
        {
            WriteToPluginLog("[VR_for_Mac] curl unavailable; refusing to enable plugin.\n");
            return 0;
        }
        if (!camera_control_ready_ || camera_control_.HasFatalError())
        {
            WriteToPluginLog("[VR_for_Mac] Camera control unavailable; plugin remains disabled.\n");
            return 0;
        }
        UpdatePilotSeatOffsetFromAircraft();
        RegisterHotKey();
        Log("[VR_for_Mac] Plugin enabled; press F6 to start remote camera syncing, F5 to stop and reset view, F7 for diagnostics, F9 to rotate heading 90 degrees.");
        return 1;
    }

    void PluginDisable()
    {
        StopPolling();
        UnregisterHotKey();
        ui_menu_.OnPluginDisable();
        settings_ui_.OnPluginDisable();
        log_buffer_.Flush();
    }

    void PluginReceiveMessage(XPLMPluginID /*from*/, int msg, void *param)
    {
        if (msg == XPLM_MSG_PLANE_LOADED)
        {
            const int plane_index = static_cast<int>(reinterpret_cast<intptr_t>(param));
            OnPlaneLoaded(plane_index);
        }
    }

    float OnFlightLoop(float /*elapsed*/, float /*elapsed_sim*/, int /*counter*/)
    {
        log_buffer_.Flush();
        const float now = XPLMGetElapsedTime();
        if (!polling_active_ || !camera_control_ready_)
        {
            ResetStatsWindow(now);
            return kTimeToRequestSec;
        }
        MaybeLogStats(now);
        if (stop_requested_)
        {
            return 0.0f;
        }
        if (capture_state_ != CaptureState::Idle || request_in_progress_)
        {
            return kTimeToRequestSec;
        }

        const float elapsed_since_last_frame = now - last_frame_timestamp_sec_;
        if (elapsed_since_last_frame < kMinTimeBetweenFramesInSec)
        {
            const float wait_time = kMinTimeBetweenFramesInSec - elapsed_since_last_frame;
            return std::max(wait_time, kTimeToRequestSec);
        }

        request_in_progress_ = true;
        if (SMART_VR_FRAME_RATE && ConsumeThrottleDelay())
        {
            const int remaining = upload_throttle_frames_.load(std::memory_order_relaxed);
            Log("Upload throttle active; pausing camera requests (%d frames remaining).", remaining);
            request_in_progress_ = false;
            capture_state_ = CaptureState::Idle;
            return kTimeToRequestSec;
        }
        CameraTarget target;
        if (!FetchRemoteTarget(target))
        {
            request_in_progress_ = false;
            return kTimeToRequestSec;
        }

        if (go_closer_active_)
        {
            ApplyGoCloserOffset(target);
        }

        if (!camera_control_.ApplyPilotHeadTarget(target))
        {
            Log("[VR_for_Mac] Failed to apply pilot head pose; skipping capture cycle.");
            request_in_progress_ = false;
            return kTimeToRequestSec;
        }

        target_ = target;
        has_target_ = true;

        capture_state_ = CaptureState::Capture;
        EnsureDrawCallback();

        return kTimeToRequestSec;
    }

    int OnDrawCallback(XPLMDrawingPhase /*phase*/, int /*is_before*/)
    {
        if (capture_state_ == CaptureState::Idle)
        {
            return 1;
        }

        if (capture_state_ == CaptureState::Capture)
        {
            const float now = XPLMGetElapsedTime();
            if ((now - last_frame_timestamp_sec_) < kMinTimeBetweenFramesInSec)
            {
                return 1;
            }

            RawFrame frame;
            bool frame_ready = false;
            const bool capture_ok = screen_capture_.CaptureFrame(frame, frame_ready);
            if (!capture_ok)
            {
                Log("[VR_for_Mac] Failed to capture frame.");
            }
            else if (frame_ready)
            {
                encoder_queue_.Enqueue(std::move(frame), log_buffer_);
                last_frame_timestamp_sec_ = now;
                frames_captured_counter_.fetch_add(1, std::memory_order_relaxed);
            }
            capture_state_ = CaptureState::Idle;
            request_in_progress_ = false;
        }
        return 1;
    }

    void OnHotKey()
    {
        if (polling_active_)
        {
            Log("[VR_for_Mac] Polling already active.");
            return;
        }
        if (!StartPolling())
        {
            Log("[VR_for_Mac] Failed to start polling; see previous log entries.");
        }
    }

    void OnStopHotKey()
    {
        if (!polling_active_)
        {
            Log("[VR_for_Mac] Polling already stopped.");
        }
        StopPolling();
        if (default_view_command_ != nullptr)
        {
            XPLMCommandOnce(default_view_command_);
        }
        Log("[VR_for_Mac] Remote camera syncing stopped via F5.");
    }

    void OnDiagnosticsHotKey()
    {
        CameraPose aircraft_pose{};
        std::array<float, 3> pilot_position{};
        std::array<float, 3> pilot_orientation{};
        bool pilot_position_valid = false;
        bool pilot_orientation_valid = false;
        if (!camera_control_.ReadRawData(
                aircraft_pose,
                pilot_position,
                pilot_position_valid,
                pilot_orientation,
                pilot_orientation_valid))
        {
            Log("[VR_for_Mac] Diagnostics (F7): camera control unavailable.");
            CameraPose fallback_pose{};
            if (camera_control_ready_ && camera_control_.SampleBasePose(fallback_pose))
            {
                Log(
                    "[VR_for_Mac] Aircraft heading (F7): %.3f degrees.",
                    NormalizeHeading(fallback_pose.heading));
                LogCockpitReferenceDistance(fallback_pose);
            }
            else
            {
                Log("[VR_for_Mac] Aircraft heading (F7) unavailable.");
                Log("[VR_for_Mac] Camera distance to cockpit reference unavailable.");
                LogCockpitReferenceFailureReason();
            }
            return;
        }

        Log("[VR_for_Mac] Aircraft heading (F7): %.3f degrees.", NormalizeHeading(aircraft_pose.heading));
        LogCockpitReferenceDistance(aircraft_pose);
        Log("[VR_for_Mac] Diagnostics (F7)");
        Log("  Aircraft raw position: x=%.3f, y=%.3f, z=%.3f", aircraft_pose.x, aircraft_pose.y, aircraft_pose.z);
        Log(
            "  Aircraft raw orientation: pitch=%.3f, heading=%.3f, roll=%.3f",
            aircraft_pose.pitch,
            aircraft_pose.heading,
            aircraft_pose.roll);

        if (pilot_position_valid)
        {
            Log(
                "  Pilot head position: x=%.3f, y=%.3f, z=%.3f",
                pilot_position[0],
                pilot_position[1],
                pilot_position[2]);
        }
        else
        {
            Log("  Pilot head position: unavailable");
        }

        if (pilot_orientation_valid)
        {
            Log(
                "  Pilot head orientation: pitch=%.3f, yaw=%.3f, roll=%.3f",
                pilot_orientation[0],
                pilot_orientation[1],
                pilot_orientation[2]);
        }
        else
        {
            Log("  Pilot head orientation: unavailable");
        }

        if (has_target_)
        {
            Log(
                "  Server target: pos[%.3f, %.3f, %.3f] orient[pitch=%.3f, heading=%.3f, roll=%.3f]",
                target_.position[0],
                target_.position[1],
                target_.position[2],
                target_.orientation[0],
                target_.orientation[1],
                target_.orientation[2]);

            CameraPose base_pose{};
            if (camera_control_.SampleBasePose(base_pose))
            {
                XPLMCameraPosition_t preview{};
                preview.x = base_pose.x + target_.position[0];
                preview.y = base_pose.y + target_.position[1];
                preview.z = base_pose.z + target_.position[2];
                preview.pitch = base_pose.pitch + target_.orientation[0];
                preview.heading = NormalizeHeading(base_pose.heading + target_.orientation[1]);
                preview.roll = base_pose.roll + target_.orientation[2];
                preview.zoom = 1.0f;

                Log(
                    "  Computed camera output: pos[%.3f, %.3f, %.3f] orient[pitch=%.3f, heading=%.3f, roll=%.3f]",
                    preview.x,
                    preview.y,
                    preview.z,
                    preview.pitch,
                    preview.heading,
                    preview.roll);
            }
            else
            {
                Log("  Computed camera output: unavailable (base pose missing)");
            }
        }
        else
        {
            Log("  Server target: unavailable");
        }
    }

    void OnRotateHotKey()
    {
        Log("[VR_for_Mac] F9 pressed; attempting 90 degree heading rotation.");
        if (!camera_control_ready_)
        {
            Log("[VR_for_Mac] Heading rotation (F9) unavailable; camera control disabled.");
            return;
        }

        float new_heading = 0.0f;
        if (!camera_control_.RotateAircraftHeading(90.0f, new_heading))
        {
            Log("[VR_for_Mac] Failed to rotate aircraft heading (F9).");
            return;
        }

        camera_control_.PrimeBasePose();
        Log("[VR_for_Mac] Rotated aircraft heading to %.1f degrees via F9.", NormalizeHeading(new_heading));
    }

    int OnGoCloserCommand(XPLMCommandPhase phase)
    {
        if (phase == xplm_CommandBegin || phase == xplm_CommandContinue)
        {
            SetGoCloserCommandActive(true);
            if (phase == xplm_CommandBegin)
            {
                Log("[VR_for_Mac] MVR Temp Get Closer command pressed.");
            }
        }
        else if (phase == xplm_CommandEnd)
        {
            SetGoCloserCommandActive(false);
            Log("[VR_for_Mac] MVR Temp Get Closer command released.");
        }
        return 1;
    }

    void SetGoCloserCommandActive(bool active)
    {
        go_closer_command_active_ = active;
        UpdateGoCloserState();
    }

    void SetGoCloserPayloadActive(bool active)
    {
        go_closer_payload_active_ = active;
        UpdateGoCloserState();
    }

    void UpdateGoCloserState()
    {
        go_closer_active_ = (go_closer_command_active_ || go_closer_payload_active_);
    }

    void ResetGoCloserState()
    {
        go_closer_command_active_ = false;
        go_closer_payload_active_ = false;
        UpdateGoCloserState();
    }

private:
    void OnPlaneLoaded(int plane_index)
    {
        if (plane_index != XPLM_USER_AIRCRAFT)
        {
            return;
        }
        UpdatePilotSeatOffsetFromAircraft();
        camera_control_.ResetSession();
        has_target_ = false;
        request_in_progress_ = false;
        capture_state_ = CaptureState::Idle;
    }

    void IncreaseUploadThrottle()
    {
        if (!SMART_VR_FRAME_RATE)
        {
            return;
        }
        const int new_streak = upload_failure_streak_.fetch_add(1, std::memory_order_relaxed) + 1;
        int current = upload_throttle_frames_.load(std::memory_order_relaxed);
        while (true)
        {
            const int desired = std::min(
                kMaxUploadThrottleFrames,
                current + kThrottleFrameStep * new_streak);
            if (desired <= current)
            {
                return;
            }
            if (upload_throttle_frames_.compare_exchange_weak(
                    current,
                    desired,
                    std::memory_order_relaxed,
                    std::memory_order_relaxed))
            {
                Log(
                    "Upload throttle increased (streak=%d, delay=%d frames).",
                    new_streak,
                    desired);
                return;
            }
        }
    }

    void RelaxUploadThrottle()
    {
        if (!SMART_VR_FRAME_RATE)
        {
            return;
        }
        upload_failure_streak_.store(0, std::memory_order_relaxed);
        int current = upload_throttle_frames_.load(std::memory_order_relaxed);
        while (current > 0)
        {
            const int desired = std::max(0, current - kThrottleRecoveryStep);
            if (upload_throttle_frames_.compare_exchange_weak(
                    current,
                    desired,
                    std::memory_order_relaxed,
                    std::memory_order_relaxed))
            {
                if (desired == 0)
                {
                    Log("Upload throttle cleared.");
                }
                return;
            }
        }
    }

    bool ConsumeThrottleDelay()
    {
        if (!SMART_VR_FRAME_RATE)
        {
            return false;
        }
        int current = upload_throttle_frames_.load(std::memory_order_relaxed);
        while (current > 0)
        {
            if (upload_throttle_frames_.compare_exchange_weak(
                    current,
                    current - 1,
                    std::memory_order_relaxed,
                    std::memory_order_relaxed))
            {
                return true;
            }
        }
        return false;
    }

    void ApplyGoCloserOffset(CameraTarget &target) const
    {
        const float pitch = target.orientation[0];
        const float heading = -target.orientation[1];
        const float roll = target.orientation[2];
        const Quaternionf head_orientation = EulerToQuaternion(pitch, heading, roll);
        const Vector3f forward_local{0.0f, 0.0f, -1.0f};
        const Vector3f offset = RotateVector(head_orientation, forward_local);
        target.position[0] += offset.x * kGoCloserOffsetMeters;
        target.position[1] += offset.y * kGoCloserOffsetMeters;
        target.position[2] += offset.z * kGoCloserOffsetMeters;
    }

    void UpdatePilotSeatOffsetFromAircraft()
    {
        const bool preset_found = specific_plane_handling_.RefreshForCurrentAircraft();
        const std::array<float, 3> preset = specific_plane_handling_.GetPilotSeatPresetArray();
        camera_control_.SetPilotHeadBaselineOffset(preset);

        const std::string vrconfig_path = specific_plane_handling_.GetVrConfigPath();
        if (preset_found)
        {
            Log(
                "[VR_for_Mac] Pilot seat PRESET_XYZ from %s: x=%.3f, y=%.3f, z=%.3f",
                vrconfig_path.c_str(),
                preset[0],
                preset[1],
                preset[2]);
        }
        else if (!vrconfig_path.empty())
        {
            if (specific_plane_handling_.HasVrConfigFile())
            {
                Log(
                    "[VR_for_Mac] Pilot seat PRESET_XYZ missing in %s; using zero offset.",
                    vrconfig_path.c_str());
            }
            else
            {
                Log(
                    "[VR_for_Mac] Pilot seat vrconfig missing at %s; using zero offset.",
                    vrconfig_path.c_str());
            }
        }
        else
        {
            Log("[VR_for_Mac] Pilot seat preset unavailable; using zero offset.");
        }

        cockpit_reference_initialized_ = false;
        cockpit_reference_available_ = false;
        cockpit_reference_file_exists_ = false;
        cockpit_reference_path_.clear();
    }

    bool EnsureCockpitReferencePoint()
    {
        if (cockpit_reference_initialized_)
        {
            return cockpit_reference_available_;
        }
        cockpit_reference_initialized_ = true;
        cockpit_reference_available_ = LoadCockpitReferencePoint();
        if (cockpit_reference_available_)
        {
            Log(
                "[VR_for_Mac] Pilot seat hotspot loaded from %s: local=(%.3f, %.3f, %.3f)",
                cockpit_reference_path_.c_str(),
                cockpit_reference_local_.x,
                cockpit_reference_local_.y,
                cockpit_reference_local_.z);
        }
        return cockpit_reference_available_;
    }

    bool LoadCockpitReferencePoint()
    {
        cockpit_reference_path_.clear();
        cockpit_reference_file_exists_ = false;

        char aircraft_name[256] = {};
        char aircraft_path[512] = {};
        XPLMGetNthAircraftModel(0, aircraft_name, aircraft_path);
        std::string acf_path(aircraft_path);
        if (acf_path.empty())
        {
            return false;
        }

        acf_path = NormalizePath(acf_path);
        const std::string vrconfig_path = DeriveVrConfigPath(acf_path);
        cockpit_reference_path_ = vrconfig_path;
        std::ifstream file(vrconfig_path);
        if (!file)
        {
            return false;
        }
        cockpit_reference_file_exists_ = true;

        std::string line;
        bool pending_hotspot = false;
        bool matching_hotspot = false;
        while (std::getline(file, line))
        {
            const std::string lower = ToLowerCopy(line);
            if (pending_hotspot)
            {
                if (lower.find("end_teleport_hotspot") != std::string::npos)
                {
                    pending_hotspot = false;
                    matching_hotspot = false;
                    continue;
                }
                if (!matching_hotspot)
                {
                    continue;
                }
                if (lower.find("hotspot_position") != std::string::npos ||
                    lower.find("preset_xyz") != std::string::npos)
                {
                    const std::vector<float> floats = ExtractFloats(line);
                    if (floats.size() >= 3)
                    {
                        cockpit_reference_local_.x = floats[0];
                        cockpit_reference_local_.y = floats[1];
                        cockpit_reference_local_.z = floats[2];
                        cockpit_reference_path_ = vrconfig_path;
                        return true;
                    }
                }
                continue;
            }

            if (lower.find("begin_teleport_hotspot") != std::string::npos)
            {
                pending_hotspot = true;
                matching_hotspot =
                    (lower.find("pilot") != std::string::npos && lower.find("sitting") != std::string::npos);
            }
        }
        return false;
    }

    void LogCockpitReferenceDistance(const CameraPose &aircraft_pose)
    {
        if (!EnsureCockpitReferencePoint())
        {
            Log("[VR_for_Mac] Camera distance to cockpit reference unavailable.");
            LogCockpitReferenceFailureReason();
            return;
        }

        XPLMCameraPosition_t camera{};
        XPLMReadCameraPosition(&camera);

        const Vector3f rotated = RotateAircraftVector(aircraft_pose, cockpit_reference_local_);
        const Vector3f reference_world{
            aircraft_pose.x + rotated.x,
            aircraft_pose.y + rotated.y,
            aircraft_pose.z + rotated.z};

        const float dx = camera.x - reference_world.x;
        const float dy = camera.y - reference_world.y;
        const float dz = camera.z - reference_world.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);

        const Vector3f local_delta = RotateWorldToAircraft(
            aircraft_pose,
            {dx, dy, dz});

        Log(
            "[VR_for_Mac] Camera distance to cockpit reference: %.3f meters "
            "(world dx=%.3f, dy=%.3f, dz=%.3f | local x=%.3f, y=%.3f, z=%.3f) "
            "orientation(pitch=%.3f, heading=%.3f, roll=%.3f).",
            distance,
            dx,
            dy,
            dz,
            local_delta.x,
            local_delta.y,
            local_delta.z,
            camera.pitch,
            NormalizeHeading(camera.heading),
            camera.roll);
    }

    void LogCockpitReferenceFailureReason()
    {
        if (!cockpit_reference_initialized_)
        {
            Log("[VR_for_Mac] Cockpit reference not initialized.");
            return;
        }
        if (cockpit_reference_path_.empty())
        {
            Log("[VR_for_Mac] Cockpit reference: aircraft path unavailable.");
            return;
        }
        if (!cockpit_reference_file_exists_)
        {
            Log(
                "[VR_for_Mac] Cockpit reference: expected vrconfig at %s but file could not be opened.",
                cockpit_reference_path_.c_str());
            return;
        }
        Log(
            "[VR_for_Mac] Cockpit reference: no pilot seat teleport hotspot with HOTSPOT_POSITION or PRESET_XYZ found in %s.",
            cockpit_reference_path_.c_str());
    }

    void Log(const char *fmt, ...)
    {
        char buffer[kLogBufferSize];
        va_list args;
        va_start(args, fmt);
        std::vsnprintf(buffer, sizeof(buffer), fmt, args);
        va_end(args);
        std::string line(buffer);

        const std::string legacy_prefix = "[VR_for_Mac] ";
        if (line.rfind(legacy_prefix, 0) == 0)
        {
            line.erase(0, legacy_prefix.size());
        }

        bool had_newline = false;
        if (!line.empty() && line.back() == '\n')
        {
            line.pop_back();
            had_newline = true;
        }

        const std::time_t now = std::time(nullptr);
        std::tm local_tm{};
#if defined(_WIN32)
        localtime_s(&local_tm, &now);
#else
        localtime_r(&now, &local_tm);
#endif
        char time_buffer[16];
        std::strftime(time_buffer, sizeof(time_buffer), "%H:%M:%S", &local_tm);

        std::string formatted;
        formatted.reserve(line.size() + 16);
        formatted.append("[");
        formatted.append(time_buffer);
        formatted.append("] ");
        formatted.append(line);
        if (had_newline)
        {
            formatted.push_back('\n');
        }
        else
        {
            formatted.append("\n");
        }
        log_buffer_.Push(formatted);
    }

    void RegisterHotKey()
    {
        if (start_hotkey_id_ == nullptr)
        {
            start_hotkey_id_ = XPLMRegisterHotKey(
                XPLM_VK_F6,
                xplm_DownFlag,
                "Start VR for Mac capture",
                &VRImageClient::HotKeyDispatch,
                this);
        }
        if (stop_hotkey_id_ == nullptr)
        {
            stop_hotkey_id_ = XPLMRegisterHotKey(
                XPLM_VK_F5,
                xplm_DownFlag,
                "Stop VR for Mac capture",
                &VRImageClient::StopHotKeyDispatch,
                this);
        }
        if (diagnostics_hotkey_id_ == nullptr)
        {
            diagnostics_hotkey_id_ = XPLMRegisterHotKey(
                XPLM_VK_F7,
                xplm_DownFlag,
                "Log VR for Mac diagnostics",
                &VRImageClient::DiagnosticsHotKeyDispatch,
                this);
        }
        if (rotate_hotkey_id_ == nullptr)
        {
            rotate_hotkey_id_ = XPLMRegisterHotKey(
                XPLM_VK_F9,
                xplm_DownFlag,
                "Rotate aircraft heading clockwise by 90 degrees",
                &VRImageClient::RotateHotKeyDispatch,
                this);
        }
    }

    void UnregisterHotKey()
    {
        if (start_hotkey_id_ != nullptr)
        {
            XPLMUnregisterHotKey(start_hotkey_id_);
            start_hotkey_id_ = nullptr;
        }
        if (stop_hotkey_id_ != nullptr)
        {
            XPLMUnregisterHotKey(stop_hotkey_id_);
            stop_hotkey_id_ = nullptr;
        }
        if (diagnostics_hotkey_id_ != nullptr)
        {
            XPLMUnregisterHotKey(diagnostics_hotkey_id_);
            diagnostics_hotkey_id_ = nullptr;
        }
        if (rotate_hotkey_id_ != nullptr)
        {
            XPLMUnregisterHotKey(rotate_hotkey_id_);
            rotate_hotkey_id_ = nullptr;
        }
    }

    void RegisterCommands()
    {
        if (go_closer_command_ == nullptr)
        {
            go_closer_command_ = XPLMCreateCommand(
                kGoCloserCommandId,
                kGoCloserCommandDescription);
            if (go_closer_command_ == nullptr)
            {
                Log("[VR_for_Mac] Failed to create command %s.", kGoCloserCommandDescription);
                return;
            }
        }
        if (!go_closer_command_registered_ && go_closer_command_ != nullptr)
        {
            XPLMRegisterCommandHandler(
                go_closer_command_,
                &VRImageClient::GoCloserCommandDispatch,
                1,
                this);
            go_closer_command_registered_ = true;
        }
    }

    void UnregisterCommands()
    {
        if (go_closer_command_registered_ && go_closer_command_ != nullptr)
        {
            XPLMUnregisterCommandHandler(
                go_closer_command_,
                &VRImageClient::GoCloserCommandDispatch,
                1,
                this);
            go_closer_command_registered_ = false;
        }
    }


    bool StartPolling()
    {
        if (!camera_control_ready_)
        {
            Log("[VR_for_Mac] Camera control unavailable; cannot start polling.");
            return false;
        }
        int screen_width = 0;
        int screen_height = 0;
        XPLMGetScreenSize(&screen_width, &screen_height);
        screen_capture_.SetScreenSize(screen_width, screen_height);
        AdbHandler::EnsureAdbReady([this](const std::string &line) {
            Log("%s", line.c_str());
        });
        SendFieldOfView();
        stop_requested_ = false;
        upload_queue_.Start();
        encoder_queue_.Start();
        if (SMART_VR_FRAME_RATE)
        {
            upload_failure_streak_.store(0, std::memory_order_relaxed);
            upload_throttle_frames_.store(0, std::memory_order_relaxed);
        }
        first_jpeg_saved_.store(false, std::memory_order_relaxed);
        log_jpeg_size_pending_ = true;
        ResetGoCloserState();
        if (!flight_loop_registered_)
        {
            XPLMRegisterFlightLoopCallback(&VRImageClient::FlightLoopDispatch, kTimeToRequestSec, this);
            flight_loop_registered_ = true;
        }
        capture_state_ = CaptureState::Idle;
        request_in_progress_ = false;
        has_target_ = false;
        polling_active_ = true;
        screen_capture_.ResetSession();
        camera_control_.ResetSession();
        ResetStatsWindow(XPLMGetElapsedTime());
        LogCurrentCamera();
        Log("[VR_for_Mac] Remote camera syncing started (F6).");
        return true;
    }

    void StopPolling()
    {
        if (polling_active_)
        {
            Log("[VR_for_Mac] Remote camera syncing stopped.");
            polling_active_ = false;
            stop_requested_ = true;
            if (flight_loop_registered_)
            {
                XPLMUnregisterFlightLoopCallback(&VRImageClient::FlightLoopDispatch, this);
                flight_loop_registered_ = false;
            }
            TeardownDrawCallback();
        }
        else
        {
            stop_requested_ = true;
        }
        capture_state_ = CaptureState::Idle;
        request_in_progress_ = false;
        has_target_ = false;
        camera_control_.ResetSession();
        camera_control_.ClearPilotHeadPose();
        screen_capture_.ResetSession();
        encoder_queue_.Stop();
        upload_queue_.Stop();
        screen_capture_.ReleaseResources();
        ResetStatsWindow(XPLMGetElapsedTime());
        upload_failure_streak_.store(0, std::memory_order_relaxed);
        upload_throttle_frames_.store(0, std::memory_order_relaxed);
        log_jpeg_size_pending_ = false;
        ResetGoCloserState();
    }

    void EnsureDrawCallback()
    {
        if (draw_registered_)
        {
            return;
        }
        if (XPLMRegisterDrawCallback(&VRImageClient::DrawDispatch, xplm_Phase_Window, 1, this) == 1)
        {
            draw_registered_ = true;
        }
    }

    void TeardownDrawCallback()
    {
        if (!draw_registered_)
        {
            return;
        }
        XPLMUnregisterDrawCallback(&VRImageClient::DrawDispatch, xplm_Phase_Window, 1, this);
        draw_registered_ = false;
    }

    bool SendFieldOfView()
    {
        float horizontal_fov = 0.0f;
        float vertical_fov = 0.0f;
        if (!screen_capture_.QueryFieldOfView(horizontal_fov, vertical_fov))
        {
            Log("[VR_for_Mac] Camera FOV unavailable; skipping /send_fov request.");
            return false;
        }
        float capture_ratio = 1.0f;
        if (COROP_IMAGE_CAPTURE_TO_SPEED_UP && horizontal_fov > 0.0f)
        {
            capture_ratio = std::min(1.0f, ScreenCapture::kMetaQuest3H_FOV / horizontal_fov);
        }
        screen_capture_.SetCaptureWidthRatio(capture_ratio);
        const float effective_horizontal_fov =
            COROP_IMAGE_CAPTURE_TO_SPEED_UP ? horizontal_fov * capture_ratio : horizontal_fov;

        CURL *curl = curl_easy_init();
        if (!curl)
        {
            Log("[VR_for_Mac] curl_easy_init failed for FOV post.");
            return false;
        }

        const std::string url = ComposeUrl(kSendFovEndpoint);
        std::ostringstream payload_stream;
        payload_stream.setf(std::ios::fixed);
        payload_stream.precision(6);
        payload_stream << "{\"vertical_fov\":" << vertical_fov << ",\"horizontal_fov\":" << effective_horizontal_fov << "}";
        const std::string payload = payload_stream.str();

        if (COROP_IMAGE_CAPTURE_TO_SPEED_UP)
        {
            Log(
                "[VR_for_Mac] Sending /send_fov request: horiz=%.2f deg (ratio=%.3f) vert=%.2f deg.",
                effective_horizontal_fov,
                capture_ratio,
                vertical_fov);
        }
        else
        {
            Log(
                "[VR_for_Mac] Sending /send_fov request: horiz=%.2f deg vert=%.2f deg.",
                effective_horizontal_fov,
                vertical_fov);
        }
        log_buffer_.Flush();

        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, kSendFovTimeoutMs);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, kSendFovTimeoutMs);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlDiscard);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(payload.size()));

        struct curl_slist *headers = nullptr;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

        const CURLcode result = curl_easy_perform(curl);
        long status_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);

        if (result != CURLE_OK)
        {
            Log("[VR_for_Mac] Failed to send FOV to %s: %s", url.c_str(), curl_easy_strerror(result));
        }
        else if (status_code < 200 || status_code >= 300)
        {
            Log("[VR_for_Mac] Unexpected status %ld from /send_fov endpoint.", status_code);
        }
        else
        {
            if (COROP_IMAGE_CAPTURE_TO_SPEED_UP)
            {
                Log(
                    "[VR_for_Mac] Sent FOV horiz=%.2f deg (ratio=%.3f) vert=%.2f deg.",
                    effective_horizontal_fov,
                    capture_ratio,
                    vertical_fov);
            }
            else
            {
                Log(
                    "[VR_for_Mac] Sent FOV horiz=%.2f deg vert=%.2f deg.",
                    effective_horizontal_fov,
                    vertical_fov);
            }
        }

        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);

        return (result == CURLE_OK && status_code >= 200 && status_code < 300);
    }

    bool FetchRemoteTarget(CameraTarget &out_target)
    {
        constexpr int kMaxRequestFovRetries = 3;
        int fov_retry_count = 0;

        while (true)
        {
            std::string payload;
            CURL *curl = curl_easy_init();
            if (!curl)
            {
                Log("[VR_for_Mac] curl_easy_init failed.");
                return false;
            }

            const std::string url = ComposeUrl(kGetCameraEndpoint);
            int mouse_x = 0;
            int mouse_y = 0;
            XPLMGetMouseLocationGlobal(&mouse_x, &mouse_y);
            if (COROP_IMAGE_CAPTURE_TO_SPEED_UP)
            {
                int screen_width = 0;
                int screen_height = 0;
                if (screen_capture_.GetCachedScreenSize(screen_width, screen_height) && screen_width > 0)
                {
                    const float ratio = screen_capture_.GetCaptureWidthRatio();
                    if (ratio > 0.0f && ratio < 1.0f)
                    {
                        const int capture_width =
                            static_cast<int>(std::lround(static_cast<float>(screen_width) * ratio));
                        const int capture_x = std::max(0, (screen_width - capture_width) / 2);
                        mouse_x -= capture_x;
                        if (capture_width > 0)
                        {
                            if (mouse_x < 0)
                            {
                                mouse_x = 0;
                            }
                            else if (mouse_x >= capture_width)
                            {
                                mouse_x = capture_width - 1;
                            }
                        }
                    }
                }
            }
            std::string request_body = std::string("{\"mouse_x\":") + std::to_string(mouse_x) +
                                       ",\"mouse_y\":" + std::to_string(mouse_y) + "}";

            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_POST, 1L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, kHttpTimeoutMs);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, kHttpTimeoutMs);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlWriteToString);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &payload);
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request_body.c_str());
            curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(request_body.size()));

            struct curl_slist *headers = nullptr;
            headers = curl_slist_append(headers, "Content-Type: application/json");
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

            const CURLcode result = curl_easy_perform(curl);
            long status_code = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);

            if (result != CURLE_OK)
            {
                Log(
                    "[VR_for_Mac] Failed to fetch camera state from %s: %s",
                    url.c_str(),
                    curl_easy_strerror(result));
                return false;
            }
            if (status_code != 200)
            {
                Log("[VR_for_Mac] Unexpected status %ld from camera server.", status_code);
                return false;
            }

            int request_fov_flag = 0;
            if (ParseJsonIntValue(payload, "request_fov", request_fov_flag) && request_fov_flag != 0)
            {
                ++fov_retry_count;
                Log(
                    "[VR_for_Mac] Server requested updated FOV (request_fov=%d, attempt %d).",
                    request_fov_flag,
                    fov_retry_count);
                SendFieldOfView();
                if (fov_retry_count >= kMaxRequestFovRetries)
                {
                    Log("[VR_for_Mac] Aborting /get_camera after repeated request_fov responses.");
                    return false;
                }
                continue;
            }

            bool go_closer = false;
            if (!ParseCameraPayload(payload, out_target, go_closer))
            {
                Log("Invalid JSON payload from camera server.");
                return false;
            }
            SetGoCloserPayloadActive(go_closer);
            return true;
        }
    }

    void EncodeAndSubmit(RawFrame frame)
    {
        EncodedImage encoded;
        const int jpeg_quality = GetJpegQuality();
        if (SEND_RAW_IMAGES)
        {
            if (frame.width <= 0 || frame.height <= 0 || frame.rgb.empty())
            {
                Log("[VR_for_Mac] Raw frame invalid; skipping capture.");
                return;
            }
            encoded.content_type = "application/octet-stream";
            encoded.data = std::move(frame.rgb);
            encoded.width = frame.width;
            encoded.height = frame.height;
        }
        else if (!ImageEncoding::EncodeFrame(
                    frame,
                    USE_ASTC_FORMAT,
                    jpeg_quality,
                    encoded,
                    log_buffer_))
        {
            Log("[VR_for_Mac] Image encode failed; skipping frame.");
            return;
        }

        if (!SEND_RAW_IMAGES &&
            log_jpeg_size_pending_ &&
            (encoded.content_type.empty() || encoded.content_type == "image/jpeg"))
        {
            Log("JPEG payload size: %zu bytes.", encoded.data.size());
            log_jpeg_size_pending_ = false;
        }

        upload_queue_.Enqueue(std::move(encoded), log_buffer_);
    }

    void PostImage(const EncodedImage &image)
    {
        if (image.data.empty())
        {
            Log("[VR_for_Mac] Upload skipped: empty payload.");
            return;
        }
        if (SMART_VR_FRAME_RATE && upload_throttle_frames_.load(std::memory_order_relaxed) > 0)
        {
            return;
        }

        if (SAVE_FIRST_SCREEN_CAPTURE)
        {
            SaveFirstImageIfNeeded(image);
        }

        CURL *curl = curl_easy_init();
        if (!curl)
        {
            Log("[VR_for_Mac] curl_easy_init failed for upload.");
            return;
        }

        const std::string url = ComposeUrl(kUploadImageEndpoint);
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, kUploadTimeoutMs);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, kUploadTimeoutMs);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, image.data.data());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(image.data.size()));
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlDiscard);

        struct curl_slist *headers = nullptr;
        const std::string content_type =
            image.content_type.empty() ? "image/jpeg" : image.content_type;
        const std::string header_line = "Content-Type: " + content_type;
        headers = curl_slist_append(headers, header_line.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

        const CURLcode result = curl_easy_perform(curl);
        long status_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);
        if (result != CURLE_OK || status_code < 200 || status_code >= 300)
        {
            Log(
                "[VR_for_Mac] Failed to upload frame (status %ld): %s",
                status_code,
                curl_easy_strerror(result));
            IncreaseUploadThrottle();
        }
        else
        {
            uploads_completed_counter_.fetch_add(1, std::memory_order_relaxed);
            RelaxUploadThrottle();
        }

        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
    }

    bool ConvertRawCaptureToJpeg(const EncodedImage &image, std::vector<unsigned char> &out_jpeg)
    {
        if (image.width <= 0 || image.height <= 0)
        {
            Log("[VR_for_Mac] Cannot convert raw capture: missing dimensions (%d x %d).", image.width, image.height);
            return false;
        }
        const std::size_t expected_size =
            static_cast<std::size_t>(image.width) *
            static_cast<std::size_t>(image.height) *
            static_cast<std::size_t>(ScreenCapture::kBytesPerPixel);
        if (image.data.size() != expected_size)
        {
            Log("[VR_for_Mac] Cannot convert raw capture: size mismatch (%zu vs expected %zu).", image.data.size(), expected_size);
            return false;
        }

        tjhandle compressor = tjInitCompress();
        if (compressor == nullptr)
        {
            Log("[VR_for_Mac] tjInitCompress failed while converting raw capture.");
            return false;
        }

        unsigned char *jpeg_buffer = nullptr;
        unsigned long jpeg_size = 0;
        const int pitch = image.width * ScreenCapture::kBytesPerPixel;
        const int result = tjCompress2(
            compressor,
            image.data.data(),
            image.width,
            pitch,
            image.height,
            TJPF_RGB,
            &jpeg_buffer,
            &jpeg_size,
            TJSAMP_444,
            GetJpegQuality(),
            TJFLAG_FASTDCT | TJFLAG_FASTUPSAMPLE);

        tjDestroy(compressor);

        if (result != 0 || jpeg_buffer == nullptr || jpeg_size == 0)
        {
            if (jpeg_buffer != nullptr)
            {
                tjFree(jpeg_buffer);
            }
            Log("[VR_for_Mac] tjCompress2 failed while converting raw capture.");
            return false;
        }

        out_jpeg.assign(jpeg_buffer, jpeg_buffer + jpeg_size);
        tjFree(jpeg_buffer);
        return true;
    }

    void SaveFirstImageIfNeeded(const EncodedImage &image)
    {
        if (first_jpeg_saved_.load(std::memory_order_relaxed))
        {
            return;
        }
        bool expected = false;
        if (!first_jpeg_saved_.compare_exchange_strong(expected, true))
        {
            return;
        }

        auto reset_flag = [this]() {
            first_jpeg_saved_.store(false, std::memory_order_relaxed);
        };

        const bool is_jpeg = image.content_type.empty() || image.content_type == "image/jpeg";
        const unsigned char *data_ptr = nullptr;
        std::size_t data_size = 0;
        std::vector<unsigned char> converted_jpeg;
        if (is_jpeg)
        {
            data_ptr = image.data.data();
            data_size = image.data.size();
        }
        else
        {
            if (!ConvertRawCaptureToJpeg(image, converted_jpeg))
            {
                reset_flag();
                return;
            }
            data_ptr = converted_jpeg.data();
            data_size = converted_jpeg.size();
        }

        std::ofstream file(kFirstImageDumpPath, std::ios::binary);
        if (!file)
        {
            Log("[VR_for_Mac] Failed to open %s for first JPEG dump.", kFirstImageDumpPath);
            reset_flag();
            return;
        }

        Log("[VR_for_Mac] Saving first screen capture to %s (%zu bytes).", kFirstImageDumpPath, data_size);

        file.write(
            reinterpret_cast<const char *>(data_ptr),
            static_cast<std::streamsize>(data_size));
        if (!file)
        {
            Log("[VR_for_Mac] Failed to write first JPEG to %s.", kFirstImageDumpPath);
            reset_flag();
            return;
        }

        Log("[VR_for_Mac] Saved first JPEG to %s.", kFirstImageDumpPath);
    }

    int GetJpegQuality() const
    {
        return jpeg_quality_.load(std::memory_order_relaxed);
    }

    static int ClampQuality(int value)
    {
        if (value < SettingsUI::kMinQuality)
        {
            return SettingsUI::kMinQuality;
        }
        if (value > SettingsUI::kMaxQuality)
        {
            return SettingsUI::kMaxQuality;
        }
        return value;
    }

    void ApplyJpegQuality(int quality, SettingsUI::Action action)
    {
        const int clamped = ClampQuality(quality);
        jpeg_quality_.store(clamped, std::memory_order_relaxed);
        log_jpeg_size_pending_ = true;
        const char *verb = (action == SettingsUI::Action::Save) ? "saved" : "applied";
        Log("[VR_for_Mac] JPEG quality %s: %d.", verb, clamped);
        settings_ui_.SyncQuality(clamped);
    }

    void OnUploadQueueDrop()
    {
        frames_dropped_counter_.fetch_add(1, std::memory_order_relaxed);
        IncreaseUploadThrottle();
    }

    void ResetStatsWindow(float now)
    {
        stats_window_start_sec_ = now;
        frames_captured_counter_.store(0, std::memory_order_relaxed);
        uploads_completed_counter_.store(0, std::memory_order_relaxed);
        frames_dropped_counter_.store(0, std::memory_order_relaxed);
    }

    void MaybeLogStats(float now)
    {
        if ((now - stats_window_start_sec_) < kStatsLogIntervalSec)
        {
            return;
        }
        const float window_duration = now - stats_window_start_sec_;
        const std::size_t frames_captured = frames_captured_counter_.exchange(0, std::memory_order_relaxed);
        const std::size_t uploads_completed = uploads_completed_counter_.exchange(0, std::memory_order_relaxed);
        const std::size_t frames_dropped = frames_dropped_counter_.exchange(0, std::memory_order_relaxed);
        const float avg_fps = window_duration > 0.0f ? static_cast<float>(frames_captured) / window_duration : 0.0f;
        Log(
            "[VR_for_Mac] Stats (last %.0f s): avg FPS=%.2f, uploaded=%zu, dropped=%zu",
            window_duration,
            avg_fps,
            uploads_completed,
            frames_dropped);
        stats_window_start_sec_ = now;
    }

    void LogCurrentCamera()
    {
        XPLMCameraPosition_t snapshot{};
        XPLMReadCameraPosition(&snapshot);
        Log("[VR_for_Mac] Current camera position: x=%.3f, y=%.3f, z=%.3f | roll=%.3f, pitch=%.3f, yaw=%.3f",
            snapshot.x,
            snapshot.y,
            snapshot.z,
            snapshot.roll,
            snapshot.pitch,
            NormalizeHeading(snapshot.heading));
    }

    static float FlightLoopDispatch(float elapsed, float elapsed_sim, int counter, void *refcon)
    {
        auto *self = static_cast<VRImageClient *>(refcon);
        return self->OnFlightLoop(elapsed, elapsed_sim, counter);
    }

    static int DrawDispatch(XPLMDrawingPhase phase, int is_before, void *refcon)
    {
        auto *self = static_cast<VRImageClient *>(refcon);
        return self->OnDrawCallback(phase, is_before);
    }

    static void HotKeyDispatch(void *refcon)
    {
        auto *self = static_cast<VRImageClient *>(refcon);
        self->OnHotKey();
    }

    static void StopHotKeyDispatch(void *refcon)
    {
        auto *self = static_cast<VRImageClient *>(refcon);
        self->OnStopHotKey();
    }

    static void DiagnosticsHotKeyDispatch(void *refcon)
    {
        auto *self = static_cast<VRImageClient *>(refcon);
        self->OnDiagnosticsHotKey();
    }

    static void RotateHotKeyDispatch(void *refcon)
    {
        auto *self = static_cast<VRImageClient *>(refcon);
        self->OnRotateHotKey();
    }

    static int GoCloserCommandDispatch(XPLMCommandRef /*command*/, XPLMCommandPhase phase, void *refcon)
    {
        auto *self = static_cast<VRImageClient *>(refcon);
        return self->OnGoCloserCommand(phase);
    }

    bool polling_active_{false};
    bool request_in_progress_{false};
    bool has_target_{false};
    bool stop_requested_{false};
    bool draw_registered_{false};
    bool flight_loop_registered_{false};
    bool camera_control_ready_{false};
    bool cockpit_reference_initialized_{false};
    bool cockpit_reference_available_{false};
    bool cockpit_reference_file_exists_{false};

    CaptureState capture_state_{CaptureState::Idle};
    float last_frame_timestamp_sec_{-kMinTimeBetweenFramesInSec};
    float stats_window_start_sec_{0.0f};
    std::atomic<std::size_t> frames_captured_counter_{0};
    std::atomic<std::size_t> uploads_completed_counter_{0};
    std::atomic<std::size_t> frames_dropped_counter_{0};
    std::atomic<bool> first_jpeg_saved_{false};

    CameraTarget target_{};
    Vector3f cockpit_reference_local_{};
    std::string cockpit_reference_path_{};
    bool go_closer_active_{false};
    bool go_closer_payload_active_{false};
    bool go_closer_command_active_{false};

    XPLMHotKeyID start_hotkey_id_{nullptr};
    XPLMHotKeyID stop_hotkey_id_{nullptr};
    XPLMHotKeyID diagnostics_hotkey_id_{nullptr};
    XPLMHotKeyID rotate_hotkey_id_{nullptr};
    XPLMCommandRef default_view_command_{nullptr};
    XPLMCommandRef go_closer_command_{nullptr};
    bool go_closer_command_registered_{false};

    LogBuffer log_buffer_;
    UploadQueue upload_queue_;
    EncodingQueue encoder_queue_;
    CameraControl camera_control_;
    ScreenCapture screen_capture_;
    SettingsUI settings_ui_;
    UiMenu ui_menu_;
    SpecificPlaneHandling specific_plane_handling_;

    std::atomic<int> jpeg_quality_{kDefaultJpegQuality};
    std::atomic<int> upload_failure_streak_{0};
    std::atomic<int> upload_throttle_frames_{0};
    bool log_jpeg_size_pending_{false};
};

// ----------------------------------------------------------------------------
} // namespace

static vr_image_client::VRImageClient gPlugin;

extern "C"
{

PLUGIN_API int XPluginStart(char *out_name, char *out_sig, char *out_desc)
{
    return gPlugin.PluginStart(out_name, out_sig, out_desc);
}

PLUGIN_API void XPluginStop(void)
{
    gPlugin.PluginStop();
}

PLUGIN_API void XPluginDisable(void)
{
    gPlugin.PluginDisable();
}

PLUGIN_API int XPluginEnable(void)
{
    return gPlugin.PluginEnable();
}

PLUGIN_API void XPluginReceiveMessage(XPLMPluginID inFromWho, int inMessage, void *inParam)
{
    gPlugin.PluginReceiveMessage(inFromWho, inMessage, inParam);
}

} // extern "C"

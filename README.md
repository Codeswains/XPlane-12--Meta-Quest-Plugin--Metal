# X-Plane 12 – VR Plugin for macOS (Meta Quest 2)

A fork project for supporting the Meta Quest 2 headset and Apple Silicon.

Original project: https://github.com/lovecode1/Meta-Quest-3-with-X-Plane-12--Main

## What this plugin does

This plugin retrieves the camera position from the VR headset and moves the X-Plane camera to match that position.
It then captures a screenshot and uploads it back to the VR headset.

The goal is to achieve extremely high performance with minimal latency.


## X Plane 12 SDK download:
https://developer.x-plane.com/sdk/plugin-sdk-downloads/

I used "X-Plane SDK 4.3.0 for Windows, Linux and Mac ZIP (X-Plane 12.4.0 & newer)"

## XCode version
I used version: Version 26.5

Most likely other version should work fine too.

## Regression tests

The repo includes a small Catch2-based CMake test harness for code that can be
tested outside X-Plane.

```sh
cmake -S . -B build/tests -DBUILD_PLUGIN_TESTS=ON
cmake --build build/tests
ctest --test-dir build/tests
```

If your X-Plane SDK is not in `~/Documents/XPlane SDK/SDK`,
pass it explicitly:

```sh
cmake -S . -B build/tests -DXPSDK_ROOT="/path/to/XPlane SDK/SDK"
```

## X Plane 11 support:
Most likely if you build it for x86_64 too it will support X Plane 11 too.
You might also need to use an older SDK version but maybe not.

## Meta Quest 3 App:
https://github.com/lovecode1/XPlane-12--Meta-Quest--Unity-App

# X-Plane 12 – VR Plugin for macOS (Meta Quest 2)

> **Warning! Project Under Development**
>
> This fork of the main project is to try to implement this for Quest 2 running on MacOS Tahoe (26.x). This plugin does NOT currently work well, probably due to reliance on OpenGL which Apple has moved on from. The next steps will be to migrate the project over to Metal API calls to see if that improves performance to a useable level.
>
> -- *Mike*


## What this plugin does

This plugin retrieves the camera position from the VR headset and moves the X-Plane camera to match that position.
It then captures a screenshot and uploads it back to the VR headset.

The goal is to achieve extremely high performance with minimal latency.


## X Plane 12 SDK download:
https://developer.x-plane.com/sdk/plugin-sdk-downloads/

I used "X-Plane SDK 4.2.0 for Windows, Linux and Mac ZIP (X-Plane 12.3.0 & newer)"

## XCode version
I used version: Version 16.3

Most likely other version should work fine too.

## X Plane 11 support:
Most likely if you build it for x86_64 too it will support X Plane 11 too.
You might also need to use an older SDK version but maybe not.

## Meta Quest App:
https://github.com/lovecode1/XPlane-12--Meta-Quest--Unity-App

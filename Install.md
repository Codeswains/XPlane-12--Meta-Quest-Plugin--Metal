//
//  Install.md
//  X-Plane-12-VR_Camera
//
//

# Getting Started

This C++ X-Plane 12 Plugin project requires several dependencies to be installed and available in your Xcode project.

## Prerequisites
- XPlane Plugin SDK
- libjpeg-turbo

### XPlane Plugin SDK
Download the latest X-Plane SDK zip file. Inside the file will be a folder named SDK. Place this folder in the root folder of this project and keep the name as SDK. Restart XCode and the XPLM and XPWidgets frameworks should be available.

### libjpeg-turbo
Install the libjpeg-turbo package using your package manager. For example, on macOS you can use Homebrew: `brew install libjpeg-turbo`. Then add a symlink to the installed libjpeg-turbo source folder to your project root folder: `ln -s /opt/homebrew/Cellar/jpeg-turbo .`.

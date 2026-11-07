# InputSource - Windows Deployment Guide

## 1. Overview

InputSource integrates three input sources:

- Direct
- Recorded
- Webcam

The application is built using C++20, Qt 6, and OpenCV.

This document describes how to configure, build, package, and run InputSource independently on Windows.

## 2. Validated Build Environment

- Operating System: Windows 11
- Compiler: MSVC 14.51 (Visual Studio 2026)
- CMake: 4.3.1
- Qt: Qt 6 through vcpkg
- OpenCV: 4.12.0
- vcpkg triplet: x64-windows
- Architecture: x64

vcpkg installation:

C:/Users/ehsra/Documents/GitHub/vcpkg/installed

## 3. Project Structure

| Directory or File | Responsibility |
|---|---|
| CMakeLists.txt | Main build configuration and dependency integration |
| cmake/DeployWindows.cmake | Windows standalone deployment script |
| src/ | Application source files |
| FrameCore/ | Shared frame data structures and interfaces |
| DirectCapture/ | Direct input capture integration |
| RecordedCapture/ | Recorded input integration |
| WebcamCapture/ | Webcam capture integration |
| build-validation/ | CMake build directory |
| build-package/Debug/ | Standalone Debug package |
| build-package/Release/ | Standalone Release package |

## 4. CMake Configuration

Run from the repository root:

```powershell
cmake -S ".\InputSource" -B ".\InputSource\build-validation" -DINPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT=ON
```

## 5. Build Commands

### Debug
```powershell
cmake --build ".\InputSource\build-validation" --config Debug --parallel 4
```

Package output: `InputSource/build-package/Debug/`

### Release
```powershell
cmake --build ".\InputSource\build-validation" --config Release --parallel 4
```

Package output: `InputSource/build-package/Release/`

Debug and Release packages use their respective runtime DLLs and Qt platform plugins.

## 6. Automated Tests (CTest)

Run these commands from the repository root after configuring and building the project. The same test suite is run separately for each configuration.

### Debug
```powershell
ctest --test-dir ".\\InputSource\\build-validation" -C Debug --output-on-failure
```

### Release
```powershell
ctest --test-dir ".\\InputSource\\build-validation" -C Release --output-on-failure
```

The current Windows CI workflow runs both configurations and fails the job if any test fails. Hardware-dependent checks (GUI interaction, Direct capture, and physical webcam operation) remain manual and must be validated on a Windows machine with the required devices and environment.

## 7. Package Structure

Each package contains:

- InputSourceApp.exe
- Required non-system runtime DLLs
- Qt platform plugin
- qt.conf

The Qt platform plugin is configuration-specific:

| Configuration | Plugin |
|---|---|
| Debug | qwindowsd.dll |
| Release | qwindows.dll |

The plugin is stored in the `platforms/` directory.
The generated `qt.conf` configures Qt to load plugins from the package directory.

## 8. Running the Standalone Application

Run the application from its package directory.

### Debug
```powershell
$package = (Resolve-Path ".\InputSource\build-package\Debug").Path
Set-Location $package
.\InputSourceApp.exe
```

### Release
```powershell
$package = (Resolve-Path ".\InputSource\build-package\Release").Path
Set-Location $package
.\InputSourceApp.exe
```

The executable must run independently of the original build directory.

## 9. Deployment Implementation

Implementation file: `cmake/DeployWindows.cmake`

The deployment script performs the following tasks:

1. Validates deployment arguments.
2. Locates the application executable.
3. Selects the Qt platform plugin for the active configuration.
4. Creates a clean package directory.
5. Copies the executable and Qt platform plugin.
6. Scans runtime dependencies.
7. Copies resolved non-system DLL dependencies.
8. Excludes Windows system DLLs and API-set contract DLLs.
9. Generates qt.conf.
10. Reports unresolved runtime dependencies.

Windows system DLLs are provided by the operating system and are not copied into the package.

## 10. Validation Results

| Validation | Result |
|---|---|
| CMake configuration | Passed |
| Debug build | Passed |
| Debug package generation | Passed |
| Debug standalone execution | Passed |
| Release build | Passed |
| Release package generation | Passed |
| Release standalone execution | Passed |
| Application functionality tests | Passed |

Both Debug and Release packages were launched independently. The user confirmed that all tests passed.

## 11. Current Status

Windows standalone deployment for InputSource is complete.

Generated package directories:

- `build-package/Debug/`
- `build-package/Release/`

## 12. Future Considerations

- Verify deployment on a clean Windows machine without the development environment installed.
- Investigate optional runtime dependencies if a clean-machine test identifies missing components.
- Keep Debug and Release deployment configurations separate.
- Update this document when deployment behavior or package structure changes.

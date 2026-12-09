# InputSource - Windows Deployment Guide

## 1. Overview

InputSource integrates three input sources: Direct, Recorded, and Webcam.

The application is built using C++20, Qt 6, and OpenCV. This guide describes how to configure, build, test, package, and run the Windows application independently.

## 2. Validated Build Environment

- Operating System: Windows 11
- Compiler: MSVC 14.51 (Visual Studio 2026)
- CMake: 4.3.1
- Qt: Qt 6 through vcpkg
- OpenCV: 4.12.0
- vcpkg triplet: x64-windows
- Architecture: x64

Set VCPKG_ROOT to the root of your vcpkg checkout before configuring. Do not hard-code a developer-specific installation path into project commands.

```powershell
$env:VCPKG_ROOT = "C:\path\to\vcpkg"
if (-not (Test-Path "$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake")) {
    throw "VCPKG_ROOT does not point to a valid vcpkg checkout."
}
```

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

Run from the repository root. The vcpkg toolchain must be selected on the first configure:

```powershell
cmake -S ".\InputSource" -B ".\InputSource\build-validation" `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows `
  -DINPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT=ON
```

The project uses manifest mode through InputSource/vcpkg.json. The manifest pins the builtin baseline and declares Qt/OpenCV dependencies.

## 5. Build Commands

### Debug

```powershell
cmake --build ".\InputSource\build-validation" --config Debug --parallel 4
```

Package output: InputSource/build-package/Debug/

### Release

```powershell
cmake --build ".\InputSource\build-validation" --config Release --parallel 4
```

Package output: InputSource/build-package/Release/

Debug and Release packages use their respective runtime DLLs and Qt platform plugins.

## 6. Automated Tests (CTest)

Run after building the corresponding configuration. Run these commands from the repository root.

### Debug

```powershell
ctest --test-dir ".\InputSource\build-validation" -C Debug --output-on-failure
```

### Release

```powershell
ctest --test-dir ".\InputSource\build-validation" -C Release --output-on-failure
```

The hosted Windows CI runs both configurations and fails if a build or test fails. Hardware-dependent checks (GUI interaction, Direct capture, and physical webcam operation) remain manual and must be performed on a Windows machine with the required devices and environment.

## 7. Package Structure

Each generated package contains InputSourceApp.exe, the colocated InputSourceWorker.exe process companion, required non-system runtime DLLs discovered from both executables, the Qt platform plugin, and qt.conf. The worker is staged now so later source-factory integration can launch it from the application package; the current MainWindow does not yet launch the worker and still uses the in-process capture path.

| Configuration | Plugin |
|---|---|
| Debug | qwindowsd.dll |
| Release | qwindows.dll |

The plugin is stored in the platforms/ directory. The generated qt.conf configures Qt to load plugins from the package directory.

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

Implementation file: cmake/DeployWindows.cmake

The deployment script validates the application and worker executable paths, selects the configuration-specific Qt plugin, creates a clean package, stages both executables, scans runtime dependencies of both executables and the Qt platform plugin, excludes Windows system/API-set DLLs, generates qt.conf, and reports unresolved dependencies. CMake makes InputSourceApp depend on InputSourceWorker when deployment is enabled.

## 10. Validation Record

| Validation | Result |
|---|---|
| CMake configuration | Passed |
| Debug build | Passed |
| Debug package generation | Passed |
| Debug standalone execution | Not separately confirmed |
| Release build | Passed |
| Release package generation | Passed |
| Release standalone execution | Passed |
| Direct, Recorded, and Webcam manual operation | Passed |

The hosted Windows CI run 42370959261 completed successfully on 2026-11-07 for commit ebd1f8d: Debug 13/13 and Release 13/13 tests passed, and the standalone Release artifact was uploaded. This result applies to that commit; the workflow changes in the current commit require their own CI run.

## 11. Current Status and Future Validation

Windows standalone Release deployment has been validated on the development computer.

A clean-machine test remains outstanding. Run the Release package on a Windows machine that does not have the development toolchain, vcpkg, Qt, or OpenCV installed. Record any missing runtime dependencies and update the deployment script only if the test demonstrates a real packaging gap.

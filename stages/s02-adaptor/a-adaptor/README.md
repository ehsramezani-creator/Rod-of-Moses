# Adaptor

This directory contains the independently built Adaptor module for Rod-of-Moses.

## Current scope

The module currently provides the Adaptor placeholder window only. Actual video-stream adaptation and processing are not implemented yet.

## Structure

- `CMakeLists.txt`: standalone CMake library target named `Adaptor`.
- `include/Adaptor/AdaptorWindow.h`: public GUI interface.
- `src/AdaptorWindow.cpp`: private implementation.

## Dependency boundary

The `CppThreeOptions` GUI should use only the public `adaptor::AdaptorWindow` interface. Its implementation stays inside this directory. Internal changes to the Adaptor window should not require changes to `main.cpp`, as long as the public interface remains compatible.

## Build integration

The parent `GUI/CppThreeOptions/CMakeLists.txt` adds this directory as a subdirectory and links the executable to the `Adaptor` target. The module itself can also be configured and built independently when Qt6 Widgets is available.

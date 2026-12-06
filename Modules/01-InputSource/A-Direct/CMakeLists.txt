# Direct input-source module.
#
# This directory is included by the 01-InputSource module's CMakeLists.txt.
# The parent InputSource module is responsible for defining shared targets
# (including FrameCore) before adding the A-Direct module.

if(NOT WIN32)
    message(FATAL_ERROR "The Direct input-source module requires Windows.")
endif()

if(NOT TARGET FrameCore)
    message(FATAL_ERROR
        "Direct requires the shared FrameCore target. "
        "Define the FrameCore target before adding the A-Direct module."
    )
endif()

add_library(DirectCapture STATIC
    src/DirectCaptureSession.cpp
    src/DirectDeviceManager.cpp
    src/DirectDiagnostics.cpp
    src/DirectFrameReadback.cpp
    src/DirectFrameSource.cpp
    src/ScopedTextureUnmap.h
    include/DirectCaptureSession.h
    include/DirectDeviceManager.h
    include/DirectDiagnostics.h
    include/DirectFrameReadback.h
    include/DirectFrameSource.h
    include/OperationTiming.h
)

target_compile_features(DirectCapture
    PUBLIC
        cxx_std_20
)

set_target_properties(DirectCapture PROPERTIES
    CXX_EXTENSIONS OFF
)

if(MSVC)
    target_compile_options(DirectCapture PRIVATE /W4 /permissive-)
else()
    target_compile_options(DirectCapture PRIVATE -Wall -Wextra -Wpedantic)
endif()

target_include_directories(DirectCapture
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(DirectCapture
    PUBLIC
        FrameCore
        windowsapp
        d3d11
        dxgi
)

target_compile_definitions(DirectCapture
    PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
)

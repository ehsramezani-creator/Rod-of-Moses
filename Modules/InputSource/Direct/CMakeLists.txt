# Direct input-source module.
#
# This directory is included by Modules/InputSource/CMakeLists.txt.
# The parent InputSource module is responsible for defining shared targets
# (including FrameCore) before adding this directory.

if(NOT WIN32)
    message(FATAL_ERROR "The Direct input-source module requires Windows.")
endif()

if(NOT TARGET FrameCore)
    message(FATAL_ERROR
        "Direct requires the shared FrameCore target. "
        "Add the Common/FrameCore dependency before adding Modules/InputSource/Direct."
    )
endif()

add_library(DirectCapture STATIC
    src/DirectFrameSource.cpp
    src/ScopedTextureUnmap.h
    include/DirectFrameSource.h
    include/OperationTiming.h
)

target_compile_features(DirectCapture
    PUBLIC
        cxx_std_20
)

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

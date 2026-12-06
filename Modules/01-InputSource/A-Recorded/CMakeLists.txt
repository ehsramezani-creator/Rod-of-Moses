# Recorded input-source module.
#
# This directory is added by Modules/01-InputSource/CMakeLists.txt.
# The parent InputSource module owns dependency discovery and must:
#   1. define the shared FrameCore target;
#   2. call find_package(OpenCV 4 REQUIRED COMPONENTS core videoio);
#   3. add this directory after those dependencies are available.
#
# A-Recorded only defines its source-provider library. It does not discover
# project-wide dependencies, create fallback targets, or own application,
# worker, GUI, or test integration.

if(NOT TARGET FrameCore)
    message(FATAL_ERROR
        "A-Recorded requires the shared FrameCore target. "
        "Define FrameCore in the parent InputSource build before adding A-Recorded."
    )
endif()

if(NOT OpenCV_FOUND)
    message(FATAL_ERROR
        "A-Recorded requires OpenCV 4. "
        "The parent InputSource build must call "
        "find_package(OpenCV 4 REQUIRED COMPONENTS core videoio) "
        "before adding A-Recorded."
    )
endif()

if(NOT OpenCV_LIBS)
    message(FATAL_ERROR
        "A-Recorded requires the OpenCV core and videoio libraries. "
        "Verify the components requested by the parent InputSource build."
    )
endif()

if(NOT OpenCV_INCLUDE_DIRS)
    message(FATAL_ERROR
        "A-Recorded requires OpenCV include directories. "
        "Verify the OpenCV package configuration in the parent InputSource build."
    )
endif()

add_library(RecordedCapture STATIC
    src/RecordedFrameSource.cpp
    include/RecordedFrameSource.h
)

target_compile_features(RecordedCapture
    PUBLIC
        cxx_std_20
)

set_target_properties(RecordedCapture PROPERTIES
    CXX_EXTENSIONS OFF
)

if(MSVC)
    target_compile_options(RecordedCapture PRIVATE /W4 /permissive-)
else()
    target_compile_options(RecordedCapture PRIVATE -Wall -Wextra -Wpedantic)
endif()

# The public header includes RecordedFrameSource.h, which in turn includes
# OpenCV's videoio header. Publish both include requirements to consumers.
target_include_directories(RecordedCapture
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_include_directories(RecordedCapture SYSTEM
    PUBLIC
        ${OpenCV_INCLUDE_DIRS}
)

# FrameCore and OpenCV are public because the public Recorded API depends on
# FrameCore types and OpenCV types. Their usage requirements must reach callers.
target_link_libraries(RecordedCapture
    PUBLIC
        FrameCore
        ${OpenCV_LIBS}
)

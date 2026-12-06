# A-Webcam input-source submodule.
#
# Architectural ownership:
#   - 01-InputSource owns dependency discovery and module composition.
#   - FrameCore owns the shared frame-source contracts.
#   - A-Webcam owns only webcam capture and its FrameCore adapter.
#   - A-Webcam must not depend on A-Recorded or A-Direct.
#
# The parent Modules/01-InputSource/CMakeLists.txt must:
#   1. define the FrameCore target;
#   2. find OpenCV 4 with core, imgproc and videoio components;
#   3. call find_package(Threads REQUIRED);
#   4. add this directory after those targets/packages are available.
#
# This file deliberately does not call project(), find_package(), or add
# sibling modules. Dependency discovery and composition belong to the parent.

if(NOT TARGET FrameCore)
    message(FATAL_ERROR
        "A-Webcam requires the parent-owned FrameCore target. "
        "Define FrameCore in 01-InputSource before adding A-Webcam."
    )
endif()

if(NOT TARGET Threads::Threads)
    message(FATAL_ERROR
        "A-Webcam requires Threads::Threads. "
        "Call find_package(Threads REQUIRED) in 01-InputSource "
        "before adding A-Webcam."
    )
endif()

if(NOT OpenCV_FOUND OR NOT OpenCV_VERSION VERSION_GREATER_EQUAL "4.0")
    message(FATAL_ERROR
        "A-Webcam requires OpenCV 4 or newer. "
        "The 01-InputSource parent must find OpenCV with the "
        "core, imgproc and videoio components."
    )
endif()

if(NOT OpenCV_LIBS OR NOT OpenCV_INCLUDE_DIRS)
    message(FATAL_ERROR
        "A-Webcam requires OpenCV libraries and include directories. "
        "Check the OpenCV components discovered by 01-InputSource."
    )
endif()

add_library(WebcamCapture STATIC
    src/AsyncSourceReaderSession.cpp
    src/WebcamCapture.cpp
    src/WebcamFrameSource.cpp
    src/WindowsCameraDeviceProvider.cpp

    include/WebcamCapture.h
    include/WebcamFrameSource.h
    include/WindowsCameraDeviceProvider.h

    # Internal implementation headers; not module-level contracts.
    include/detail/AsyncFrameState.h
    include/detail/AsyncSourceReaderCallback.h
    include/detail/AsyncSourceReaderSession.h
)

target_compile_features(WebcamCapture
    PUBLIC
        cxx_std_20
)

set_target_properties(WebcamCapture PROPERTIES
    CXX_EXTENSIONS OFF
)

if(MSVC)
    target_compile_options(WebcamCapture
        PRIVATE
            /W4
            /permissive-
    )
else()
    target_compile_options(WebcamCapture
        PRIVATE
            -Wall
            -Wextra
            -Wpedantic
    )
endif()

# Public headers expose FrameCore and OpenCV types, so consumers inherit
# these include requirements. The detail headers remain implementation
# details by convention; their physical include layout is unchanged here.
target_include_directories(WebcamCapture
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_include_directories(WebcamCapture
    SYSTEM
    PUBLIC
        ${OpenCV_INCLUDE_DIRS}
)

# FrameCore and OpenCV types are part of the public Webcam API.
# Threading and Windows Media Foundation are implementation dependencies.
target_link_libraries(WebcamCapture
    PUBLIC
        FrameCore
        ${OpenCV_LIBS}
    PRIVATE
        Threads::Threads
)

if(WIN32)
    target_compile_definitions(WebcamCapture
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )

    target_link_libraries(WebcamCapture
        PRIVATE
            mfplat
            mfreadwrite
            mfuuid
            ole32
    )
endif()

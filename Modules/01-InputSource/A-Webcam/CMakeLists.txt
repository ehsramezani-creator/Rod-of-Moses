# Webcam input-source module.
#
# The parent Modules/01-InputSource build owns dependency discovery and must:
#   1. define the shared FrameCore target;
#   2. call find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc videoio);
#   3. add this directory after those dependencies are available.
#
# A-Webcam defines only its provider library. It does not create project-wide
# dependencies, worker/process infrastructure, GUI targets, demos or tests.

if(NOT TARGET FrameCore)
    message(FATAL_ERROR
        "A-Webcam requires the shared FrameCore target. "
        "Define FrameCore in the parent InputSource build before adding A-Webcam."
    )
endif()

if(NOT TARGET Threads::Threads)
    message(FATAL_ERROR
        "A-Webcam requires the platform thread target. "
        "The parent InputSource build must call find_package(Threads REQUIRED) "
        "before adding A-Webcam."
    )
endif()

if(NOT OpenCV_FOUND)
    message(FATAL_ERROR
        "A-Webcam requires OpenCV 4. The parent InputSource build must call "
        "find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc videoio) "
        "before adding A-Webcam."
    )
endif()

if(NOT OpenCV_LIBS)
    message(FATAL_ERROR
        "A-Webcam requires the OpenCV core, imgproc and videoio libraries. "
        "Verify the components requested by the parent InputSource build."
    )
endif()

if(NOT OpenCV_INCLUDE_DIRS)
    message(FATAL_ERROR
        "A-Webcam requires OpenCV include directories. "
        "Verify the OpenCV package configuration in the parent InputSource build."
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
    include/detail/AsyncFrameState.h
    include/detail/AsyncSourceReaderCallback.h
    include/detail/AsyncSourceReaderSession.h
)

target_compile_features(WebcamCapture PUBLIC cxx_std_20)

set_target_properties(WebcamCapture PROPERTIES
    CXX_EXTENSIONS OFF
)

if(MSVC)
    target_compile_options(WebcamCapture PRIVATE /W4 /permissive-)
else()
    target_compile_options(WebcamCapture PRIVATE -Wall -Wextra -Wpedantic)
endif()

target_include_directories(WebcamCapture
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_include_directories(WebcamCapture SYSTEM
    PUBLIC
        ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(WebcamCapture
    PUBLIC
        FrameCore
        ${OpenCV_LIBS}
    PRIVATE
        Threads::Threads
)

if(WIN32)
    target_compile_definitions(WebcamCapture PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )

    target_link_libraries(WebcamCapture PRIVATE
        mfplat
        mfreadwrite
        mfuuid
        ole32
    )
endif()

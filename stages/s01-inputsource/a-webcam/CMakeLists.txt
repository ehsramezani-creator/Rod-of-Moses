cmake_minimum_required(VERSION 3.25)

project(WebcamModule VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)

find_package(OpenCV 4 REQUIRED COMPONENTS
    core
    highgui
    videoio
)

# FrameCore is added by the parent InputSource project.
# Add it here only when WebcamCapture is configured independently.
if(NOT TARGET FrameCore)
    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../comfile/common-module-code/frame-core"
        "${CMAKE_CURRENT_BINARY_DIR}/FrameCore"
    )
endif()

# Reusable webcam capture library
add_library(WebcamCapture STATIC
    src/AsyncSourceReaderSession.cpp
    src/WebcamCapture.cpp
    src/WebcamFrameSource.cpp
    src/WindowsCameraDeviceProvider.cpp
)

target_include_directories(WebcamCapture
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
        ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(WebcamCapture
    PUBLIC
        FrameCore
        ${OpenCV_LIBS}
)

if(WIN32)
    target_compile_definitions(WebcamCapture
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )

    target_link_libraries(WebcamCapture
        PRIVATE
            mf
            mfplat
            mfreadwrite
            mfuuid
            ole32
    )
endif()

# Camera-independent library tests
if(BUILD_TESTING)
    add_executable(WebcamCaptureTests
        tests/WebcamCaptureTests.cpp
    )

    target_link_libraries(WebcamCaptureTests
        PRIVATE
            WebcamCapture
    )

    if(WIN32)
        target_compile_definitions(WebcamCaptureTests
            PRIVATE
                WIN32_LEAN_AND_MEAN
                NOMINMAX
        )
    endif()

    add_test(
        NAME WebcamCaptureUnitTests
        COMMAND WebcamCaptureTests
    )
endif()

# Standalone utilities are created only when this module is
# configured as the top-level CMake project.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)

    add_executable(WebcamTest
        ../../../gui/s01-inputsource/a-webcam/app/main.cpp
    )

    target_link_libraries(WebcamTest
        PRIVATE
            WebcamCapture
            ${OpenCV_LIBS}
    )

    add_executable(WebcamFrameIntegrationTest
        ../../../gui/s01-inputsource/a-webcam/app/WebcamFrameIntegrationTest.cpp
    )

    target_link_libraries(WebcamFrameIntegrationTest
        PRIVATE
            WebcamCapture
            FrameCore
            ${OpenCV_LIBS}
    )

    if(WIN32)
        target_compile_definitions(WebcamTest
            PRIVATE
                WIN32_LEAN_AND_MEAN
                NOMINMAX
        )

        target_compile_definitions(WebcamFrameIntegrationTest
            PRIVATE
                WIN32_LEAN_AND_MEAN
                NOMINMAX
        )
    endif()

endif()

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

add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../FrameCore"
    "${CMAKE_CURRENT_BINARY_DIR}/FrameCore"
)

# Reusable webcam capture library
add_library(WebcamCapture STATIC
    src/WebcamCapture.cpp
    src/WebcamFrameSource.cpp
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

# Standalone webcam test application
add_executable(WebcamTest
    app/main.cpp
)

target_link_libraries(WebcamTest
    PRIVATE
        WebcamCapture
        ${OpenCV_LIBS}
)

# Camera-independent library tests
if(BUILD_TESTING)
    add_executable(WebcamCaptureTests
        tests/WebcamCaptureTests.cpp
    )

    target_link_libraries(WebcamCaptureTests
        PRIVATE
            WebcamCapture
    )

    add_test(
        NAME WebcamCaptureUnitTests
        COMMAND WebcamCaptureTests
    )
endif()

if(WIN32)
    target_compile_definitions(WebcamCapture
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )

    target_compile_definitions(WebcamTest
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )

    if(BUILD_TESTING)
        target_compile_definitions(WebcamCaptureTests
            PRIVATE
                WIN32_LEAN_AND_MEAN
                NOMINMAX
        )
    endif()
endif()

# Real-camera integration test for WebcamFrameSource and FrameCore
add_executable(WebcamFrameIntegrationTest
    app/WebcamFrameIntegrationTest.cpp
)

target_link_libraries(WebcamFrameIntegrationTest
    PRIVATE
        WebcamCapture
        FrameCore
        ${OpenCV_LIBS}
)

if(WIN32)
    target_compile_definitions(WebcamFrameIntegrationTest
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )
endif()

cmake_minimum_required(VERSION 3.25)

project(CppThreeOptions VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

qt_standard_project_setup()

# Integrate the webcam module and FrameCore.
add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../../IO-control/webcam"
    "${CMAKE_CURRENT_BINARY_DIR}/webcam"
)

# Main GUI application.
qt_add_executable(CppThreeOptions
    main.cpp
)

target_link_libraries(CppThreeOptions
    PRIVATE
        Qt6::Widgets
        WebcamCapture
        FrameCore
)

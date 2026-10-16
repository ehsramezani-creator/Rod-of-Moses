cmake_minimum_required(VERSION 3.25)

project(WebcamSelector
    VERSION 1.0.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets)

# Use the shared webcam module instead of a hard-coded .lib path.
add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../webcam"
    "${CMAKE_CURRENT_BINARY_DIR}/webcam"
)

add_executable(WebcamSelector
    src/main.cpp
)

target_link_libraries(WebcamSelector
    PRIVATE
        Qt6::Widgets
        WebcamCapture
)

if(MSVC)
    target_compile_options(WebcamSelector PRIVATE /W4)
endif()

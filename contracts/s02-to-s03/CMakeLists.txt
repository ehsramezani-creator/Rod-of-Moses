cmake_minimum_required(VERSION 3.25)
project(S02ToS03FrameContract VERSION 1.0 LANGUAGES CXX)

find_package(OpenCV 4 REQUIRED COMPONENTS core)

add_library(S02ToS03FrameContract INTERFACE)
target_include_directories(S02ToS03FrameContract INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    ${OpenCV_INCLUDE_DIRS})
target_link_libraries(S02ToS03FrameContract INTERFACE ${OpenCV_LIBS})
target_compile_features(S02ToS03FrameContract INTERFACE cxx_std_20)

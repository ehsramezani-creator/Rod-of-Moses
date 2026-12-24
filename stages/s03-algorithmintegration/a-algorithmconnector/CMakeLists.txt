cmake_minimum_required(VERSION 3.25)

project(AlgorithmConnector VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The connector contract consumes only the versioned S02->S03 data contract.
add_library(AlgorithmConnector INTERFACE)

target_include_directories(AlgorithmConnector
    INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(AlgorithmConnector
    INTERFACE
        S02ToS03FrameContract
)

target_compile_features(AlgorithmConnector INTERFACE cxx_std_20)

cmake_minimum_required(VERSION 3.25)

project(Adaptor VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_library(Adaptor STATIC
    src/AdaptorWindow.cpp
)

target_include_directories(Adaptor
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(Adaptor
    PUBLIC
        Qt6::Widgets
)

target_compile_features(Adaptor PUBLIC cxx_std_20)

add_executable(AdaptorDemo
    src/main.cpp
)

target_link_libraries(AdaptorDemo
    PRIVATE
        Adaptor
        Qt6::Widgets
)

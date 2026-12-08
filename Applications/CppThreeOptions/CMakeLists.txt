cmake_minimum_required(VERSION 3.25)

project(CppThreeOptions VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

qt_standard_project_setup()

# Enable CTest at the top level so tests from submodules
# can be discovered from the main build directory.
include(CTest)

# Compose modules in dependency order. InputSource defines FrameCore first.
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../Modules/01-InputSource" "${CMAKE_CURRENT_BINARY_DIR}/inputsource")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../Modules/02-Adaptor" "${CMAKE_CURRENT_BINARY_DIR}/adaptor")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../Modules/03-Algorithms" "${CMAKE_CURRENT_BINARY_DIR}/algorithms")

qt_add_executable(CppThreeOptions
    main.cpp
)

target_link_libraries(CppThreeOptions
    PRIVATE
        Qt6::Widgets
        WebcamCapture
        RecordedCapture
        FrameCore
        Adaptor
)

if(WIN32)
    target_link_libraries(CppThreeOptions PRIVATE DirectCapture)

    target_compile_definitions(CppThreeOptions
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )
endif()

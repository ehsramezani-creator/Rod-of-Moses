cmake_minimum_required(VERSION 3.25)

project(WoWDirectCapture VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

qt_standard_project_setup()

# FrameCore may already be added by the webcam module in the parent GUI.
if(NOT TARGET FrameCore)
    set(BUILD_TESTING OFF)
    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../comfile/common-module-code/frame-core"
        "${CMAKE_CURRENT_BINARY_DIR}/FrameCore"
    )
endif()

# Reusable Windows Graphics Capture source for the shared GUI.
add_library(DirectCapture STATIC
    src/DirectFrameSource.cpp
)

target_include_directories(DirectCapture
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(DirectCapture
    PUBLIC
        FrameCore
        windowsapp
        d3d11
        dxgi
)

target_compile_definitions(DirectCapture
    PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
)

# Keep the original standalone capture utility available when this directory
# is configured as the top-level project, but do not create a second app when
# this module is included by GUI/CppThreeOptions.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    qt_add_executable(WoWDirectCapture
        ../../../gui/s01-inputsource/a-direct/main.cpp
    )

    target_link_libraries(WoWDirectCapture
        PRIVATE
            Qt6::Widgets
            DirectCapture
            FrameCore
            windowsapp
            d3d11
            dxgi
    )

    target_compile_definitions(WoWDirectCapture
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )
endif()

if(BUILD_TESTING)
    add_executable(DirectCaptureResourceTests
        tests/DirectCaptureResourceTests.cpp
    )
    target_include_directories(DirectCaptureResourceTests
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_features(DirectCaptureResourceTests PRIVATE cxx_std_20)
    add_test(
        NAME DirectCaptureResourceUnitTests
        COMMAND DirectCaptureResourceTests
    )

    add_executable(DirectCaptureIntegrationTests
        tests/DirectCaptureIntegrationTests.cpp
    )
    target_link_libraries(DirectCaptureIntegrationTests PRIVATE DirectCapture)
    target_compile_features(DirectCaptureIntegrationTests PRIVATE cxx_std_20)
    add_test(
        NAME DirectCaptureWindowsIntegrationTests
        COMMAND DirectCaptureIntegrationTests
    )
    set_tests_properties(
        DirectCaptureWindowsIntegrationTests
        PROPERTIES
            SKIP_RETURN_CODE 77
            LABELS "windows;integration"
            TIMEOUT 60
    )
endif()

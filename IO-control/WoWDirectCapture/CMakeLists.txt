cmake_minimum_required(VERSION 3.25)

project(WoWDirectCapture VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

qt_standard_project_setup()

qt_add_executable(WoWDirectCapture
    main.cpp
)

target_link_libraries(WoWDirectCapture
    PRIVATE
        Qt6::Widgets
        windowsapp
        d3d11
        dxgi
)

target_compile_definitions(WoWDirectCapture
    PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
)

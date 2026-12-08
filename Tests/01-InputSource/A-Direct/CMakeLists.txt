cmake_minimum_required(VERSION 3.25)

project(ADirectResourceTests LANGUAGES CXX)

include(CTest)

if(NOT WIN32)
    message(FATAL_ERROR "A-Direct resource tests require Windows and the D3D11 SDK.")
endif()

set(DIRECT_MODULE_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../../Modules/01-InputSource/A-Direct"
)

add_executable(ADirectResourceTests DirectCaptureResourceTests.cpp)
target_compile_features(ADirectResourceTests PRIVATE cxx_std_20)
set_target_properties(ADirectResourceTests PROPERTIES CXX_EXTENSIONS OFF)
target_include_directories(ADirectResourceTests PRIVATE
    "${DIRECT_MODULE_ROOT}/include"
    "${DIRECT_MODULE_ROOT}/src"
)
target_link_libraries(ADirectResourceTests PRIVATE d3d11 dxgi)

if(MSVC)
    target_compile_options(ADirectResourceTests PRIVATE /W4 /permissive-)
else()
    target_compile_options(ADirectResourceTests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME ADirectResourceTests COMMAND ADirectResourceTests)

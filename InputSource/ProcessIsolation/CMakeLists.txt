cmake_minimum_required(VERSION 3.25)
project(CaptureProcessIsolation VERSION 1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(CaptureWorkerProtocol STATIC src/CaptureWorkerProtocol.cpp)
target_include_directories(CaptureWorkerProtocol PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(CaptureWorkerProtocol PUBLIC cxx_std_20)

if(BUILD_TESTING)
    add_executable(CaptureWorkerProtocolTests tests/CaptureWorkerProtocolTests.cpp)
    target_link_libraries(CaptureWorkerProtocolTests PRIVATE CaptureWorkerProtocol)
    target_compile_features(CaptureWorkerProtocolTests PRIVATE cxx_std_20)
    add_test(NAME CaptureWorkerProtocolUnitTests COMMAND CaptureWorkerProtocolTests)
endif()

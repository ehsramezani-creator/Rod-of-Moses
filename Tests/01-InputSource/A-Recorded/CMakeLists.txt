cmake_minimum_required(VERSION 3.25)

project(ARecordedSourceTests LANGUAGES CXX)

include(CTest)
find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc videoio)

set(INPUTSOURCE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../Modules/01-InputSource")
add_subdirectory("${INPUTSOURCE_ROOT}/B-FrameCore" "${CMAKE_CURRENT_BINARY_DIR}/FrameCore")
add_subdirectory("${INPUTSOURCE_ROOT}/A-Recorded" "${CMAKE_CURRENT_BINARY_DIR}/RecordedCapture")

add_executable(ARecordedSourceTests RecordedFrameSourceTests.cpp)
target_compile_features(ARecordedSourceTests PRIVATE cxx_std_20)
set_target_properties(ARecordedSourceTests PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(ARecordedSourceTests PRIVATE RecordedCapture)

if(MSVC)
    target_compile_options(ARecordedSourceTests PRIVATE /W4 /permissive-)
else()
    target_compile_options(ARecordedSourceTests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME ARecordedSourceTests COMMAND ARecordedSourceTests)

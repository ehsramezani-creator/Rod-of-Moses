cmake_minimum_required(VERSION 3.25)

project(AWebcamCoreTests LANGUAGES CXX)

include(CTest)
find_package(OpenCV 4 REQUIRED COMPONENTS core)
find_package(Threads REQUIRED)

set(WEBCAM_SOURCE_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../../Modules/01-InputSource/A-Webcam/src"
)

add_executable(AWebcamCoreTests
    AWebcamCoreTests.cpp
    "${WEBCAM_SOURCE_ROOT}/AsyncSourceReaderSession.cpp"
)

target_compile_features(AWebcamCoreTests PRIVATE cxx_std_20)
set_target_properties(AWebcamCoreTests PROPERTIES CXX_EXTENSIONS OFF)

target_include_directories(AWebcamCoreTests PRIVATE
    "${WEBCAM_SOURCE_ROOT}"
    ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(AWebcamCoreTests PRIVATE
    ${OpenCV_LIBS}
    Threads::Threads
)

if(MSVC)
    target_compile_options(AWebcamCoreTests PRIVATE /W4 /permissive-)
else()
    target_compile_options(AWebcamCoreTests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME AWebcamCoreTests COMMAND AWebcamCoreTests)

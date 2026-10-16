cmake_minimum_required(VERSION 3.25)

project(WebcamSelector
    VERSION 1.0.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets)
find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc videoio)

set(WEBCAM_MODULE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../webcam"
)

set(WEBCAM_LIBRARY
    "${WEBCAM_MODULE_DIR}/build/Release/WebcamCapture.lib"
)

if(NOT EXISTS "${WEBCAM_MODULE_DIR}/include/WebcamCapture.h")
    message(FATAL_ERROR
        "WebcamCapture.h was not found: ${WEBCAM_MODULE_DIR}/include"
    )
endif()

if(NOT EXISTS "${WEBCAM_LIBRARY}")
    message(FATAL_ERROR
        "WebcamCapture.lib was not found: ${WEBCAM_LIBRARY}"
    )
endif()

add_executable(WebcamSelector
    src/main.cpp
)

target_include_directories(WebcamSelector PRIVATE
    "${WEBCAM_MODULE_DIR}/include"
    ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(WebcamSelector PRIVATE
    Qt6::Widgets
    "${WEBCAM_LIBRARY}"
    ${OpenCV_LIBS}
)

if(MSVC)
    target_compile_options(WebcamSelector PRIVATE /W4)
endif()

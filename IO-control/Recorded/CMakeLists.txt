cmake_minimum_required(VERSION 3.25)

project(RecordedModule VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)

find_package(OpenCV 4 REQUIRED COMPONENTS
    core
    imgproc
    videoio
)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

qt_standard_project_setup()

add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../FrameCore"
    "${CMAKE_CURRENT_BINARY_DIR}/FrameCore"
)

add_library(RecordedCapture STATIC
    src/RecordedFrameSource.cpp
)

target_include_directories(RecordedCapture
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../FrameCore/include"
        ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(RecordedCapture
    PUBLIC
        FrameCore
        ${OpenCV_LIBS}
)

if(WIN32)
    target_compile_definitions(RecordedCapture
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )
endif()

qt_add_executable(RecordedPlayer
    app/main.cpp
    app/RecordedPlayerWindow.h
    app/RecordedPlayerWindow.cpp
)

target_include_directories(RecordedPlayer
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../FrameCore/include"
        ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(RecordedPlayer
    PRIVATE
        Qt6::Widgets
        RecordedCapture
        ${OpenCV_LIBS}
)

if(WIN32)
    target_compile_definitions(RecordedPlayer
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )
endif()

if(BUILD_TESTING)
    add_executable(RecordedFrameSourceTests
        tests/RecordedFrameSourceTests.cpp
    )

    target_link_libraries(RecordedFrameSourceTests
        PRIVATE
            RecordedCapture
    )

    add_test(
        NAME RecordedFrameSourceUnitTests
        COMMAND RecordedFrameSourceTests
    )
endif()

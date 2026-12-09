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

# FrameCore may already have been added by the parent application
# or another input module such as WebcamCapture.
if(NOT TARGET FrameCore)
    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../comfile/common-module-code/frame-core"
        "${CMAKE_CURRENT_BINARY_DIR}/FrameCore"
    )
endif()

# Reusable video-file input library.
add_library(RecordedCapture STATIC
    src/RecordedFrameSource.cpp
)

target_include_directories(RecordedCapture
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../comfile/common-module-code/frame-core/include"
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

# Build the standalone player only when Recorded is the top-level project.
# When embedded in the main GUI, only the reusable library is added.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    find_package(Qt6 REQUIRED COMPONENTS Widgets)
    qt_standard_project_setup()

    qt_add_executable(RecordedPlayer
        ../../../gui/s01-inputsource/a-recorded/app/main.cpp
        ../../../gui/s01-inputsource/a-recorded/app/RecordedPlayerWindow.h
        ../../../gui/s01-inputsource/a-recorded/app/RecordedPlayerWindow.cpp
    )

    target_include_directories(RecordedPlayer
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/../../../comfile/common-module-code/frame-core/include"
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

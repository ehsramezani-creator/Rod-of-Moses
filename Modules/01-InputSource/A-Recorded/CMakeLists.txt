# Recorded input-source module.
#
# This directory is included by the 01-InputSource module's CMakeLists.txt.
# The parent InputSource module is responsible for defining shared targets
# (including FrameCore) and configuring OpenCV with the videoio component.

if(NOT TARGET FrameCore)
    message(FATAL_ERROR
        "Recorded requires the shared FrameCore target. "
        "Define the FrameCore target before adding the A-Recorded module."
    )
endif()

add_library(RecordedCapture STATIC
    src/RecordedFrameSource.cpp
    include/RecordedFrameSource.h
)

target_compile_features(RecordedCapture
    PUBLIC
        cxx_std_20
)

set_target_properties(RecordedCapture PROPERTIES
    CXX_EXTENSIONS OFF
)

if(MSVC)
    target_compile_options(RecordedCapture PRIVATE /W4 /permissive-)
else()
    target_compile_options(RecordedCapture PRIVATE -Wall -Wextra -Wpedantic)
endif()

target_include_directories(RecordedCapture
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(RecordedCapture
    PUBLIC
        FrameCore
        ${OpenCV_LIBS}
)

if(BUILD_TESTING)
    add_executable(RecordedFrameSourceTests
        tests/RecordedFrameSourceTests.cpp
    )

    target_link_libraries(RecordedFrameSourceTests
        PRIVATE
            RecordedCapture
    )

    target_compile_features(RecordedFrameSourceTests PRIVATE cxx_std_20)

    add_test(
        NAME RecordedFrameSourceUnitTests
        COMMAND RecordedFrameSourceTests
    )
endif()

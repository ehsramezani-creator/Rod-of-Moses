if(NOT OpenCV_FOUND OR NOT OpenCV_INCLUDE_DIRS OR NOT OpenCV_LIBS)
    message(FATAL_ERROR
        "B-FrameCore requires OpenCV core and imgproc. "
        "The 01-InputSource parent must discover OpenCV before adding B-FrameCore."
    )
endif()

add_library(FrameCore STATIC
    src/FrameManager.cpp
    src/FramePipeline.cpp
    include/FrameSource.h
    include/StandardFrame.h
    include/FrameManager.h
    include/FramePipeline.h
)

target_compile_features(FrameCore PUBLIC cxx_std_20)
set_target_properties(FrameCore PROPERTIES CXX_EXTENSIONS OFF)

target_include_directories(FrameCore
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_include_directories(FrameCore SYSTEM
    PUBLIC ${OpenCV_INCLUDE_DIRS}
)
target_link_libraries(FrameCore PUBLIC ${OpenCV_LIBS})

if(MSVC)
    target_compile_options(FrameCore PRIVATE /W4 /permissive-)
else()
    target_compile_options(FrameCore PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
    add_executable(FrameCoreTests tests/FrameCoreTests.cpp)
    target_link_libraries(FrameCoreTests PRIVATE FrameCore)
    target_compile_features(FrameCoreTests PRIVATE cxx_std_20)
    add_test(NAME FrameCoreUnitTests COMMAND FrameCoreTests)
    add_test(
        NAME FrameCoreCheckFailureExitContract
        COMMAND FrameCoreTests --verify-check-failure
    )
    set_tests_properties(
        FrameCoreCheckFailureExitContract
        PROPERTIES WILL_FAIL TRUE
    )
endif()

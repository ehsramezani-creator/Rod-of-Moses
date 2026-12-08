cmake_minimum_required(VERSION 3.21)

project(FrameCore VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)

find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc)

add_library(FrameCore STATIC
    src/FrameManager.cpp
    src/FramePipeline.cpp
)

target_include_directories(FrameCore
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
        ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(FrameCore PUBLIC ${OpenCV_LIBS})

if(BUILD_TESTING)
    add_executable(FrameCoreTests tests/FrameCoreTests.cpp)
    target_link_libraries(FrameCoreTests PRIVATE FrameCore)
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

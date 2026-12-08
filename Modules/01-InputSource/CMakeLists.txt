cmake_minimum_required(VERSION 3.25)

project(InputSource VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc videoio)
find_package(Threads REQUIRED)

include(CTest)

# Shared contracts must be defined before any provider module is added.
add_subdirectory(B-FrameCore)

# Providers are independent consumers of B-FrameCore.
add_subdirectory(A-Recorded)
add_subdirectory(A-Webcam)
if(WIN32)
    add_subdirectory(A-Direct)
endif()

# B-Common composes providers and owns the worker/process boundary.
add_subdirectory(B-Common)

# Recorded provider regression tests live in the project-level Tests tree.
if(BUILD_TESTING)
    add_executable(RecordedFrameSourceTests
        "${CMAKE_CURRENT_SOURCE_DIR}/../../Tests/01-InputSource/A-Recorded/RecordedFrameSourceTests.cpp"
    )
    target_link_libraries(RecordedFrameSourceTests
        PRIVATE RecordedCapture
    )
    target_compile_features(RecordedFrameSourceTests PRIVATE cxx_std_20)
    add_test(
        NAME RecordedFrameSourceUnitTests
        COMMAND RecordedFrameSourceTests
    )
    set_tests_properties(RecordedFrameSourceUnitTests
        PROPERTIES LABELS "inputsource;recorded;unit"
    )
endif()

# The application is composed only when its external integration modules are
# supplied by the containing project. This keeps 01-InputSource independently
# understandable and prevents it from owning Adaptor or AlgorithmManager.
if(TARGET Adaptor AND TARGET AlgorithmManagementUi)
    find_package(Qt6 REQUIRED COMPONENTS Widgets)

    add_executable(InputSourceApp Application/main.cpp)
    target_compile_definitions(InputSourceApp
        PRIVATE INPUTSOURCE_APP_VERSION="${PROJECT_VERSION}"
    )
    target_include_directories(InputSourceApp
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/B-FrameCore/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/A-Webcam/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/A-Recorded/include"
            "${OpenCV_INCLUDE_DIRS}"
    )
    target_link_libraries(InputSourceApp
        PRIVATE
            Qt6::Widgets
            FrameCore
            WebcamCapture
            RecordedCapture
            Adaptor
            AlgorithmManagementUi
            ${OpenCV_LIBS}
    )

    if(WIN32)
        target_include_directories(InputSourceApp
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/B-Common/ProcessIsolation/include"
                "${CMAKE_CURRENT_SOURCE_DIR}/B-Common/src"
        )
        target_link_libraries(InputSourceApp PRIVATE CapturePipeline)
        target_compile_definitions(InputSourceApp
            PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
        )
    endif()
endif()

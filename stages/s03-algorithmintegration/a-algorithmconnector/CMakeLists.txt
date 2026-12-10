cmake_minimum_required(VERSION 3.25)

project(AlgorithmConnector VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The connector contract consumes Adaptor's NormalizedFrame and FrameCore's
# source descriptor contract, without linking to Adaptor or capture backends.
add_library(AlgorithmConnector INTERFACE)

target_include_directories(AlgorithmConnector
    INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/../../s02-adaptor/a-adaptor/include
)

target_link_libraries(AlgorithmConnector
    INTERFACE
        FrameCore
)

target_compile_features(AlgorithmConnector INTERFACE cxx_std_20)

include(CTest)
if(BUILD_TESTING)
    add_executable(AlgorithmConnectorContractTests
        tests/AlgorithmConnectorContractTests.cpp
    )

    target_link_libraries(AlgorithmConnectorContractTests
        PRIVATE
            AlgorithmConnector
    )

    add_test(
        NAME AlgorithmConnectorContractUnitTests
        COMMAND AlgorithmConnectorContractTests
    )

    add_executable(AlgorithmExecutionTests
        tests/AlgorithmExecutionTests.cpp
    )

    target_link_libraries(AlgorithmExecutionTests
        PRIVATE
            AlgorithmConnector
    )

    add_test(
        NAME AlgorithmExecutionUnitTests
        COMMAND AlgorithmExecutionTests
    )

    add_executable(SourceSessionGateTests
        tests/SourceSessionGateTests.cpp
    )

    target_link_libraries(SourceSessionGateTests
        PRIVATE
            AlgorithmConnector
    )

    add_test(
        NAME SourceSessionGateUnitTests
        COMMAND SourceSessionGateTests
    )

    add_executable(BoundedFrameQueueTests
        tests/BoundedFrameQueueTests.cpp
    )

    target_link_libraries(BoundedFrameQueueTests
        PRIVATE
            AlgorithmConnector
    )

    add_test(
        NAME BoundedFrameQueueUnitTests
        COMMAND BoundedFrameQueueTests
    )

    add_executable(AlgorithmWorkerMetricsStateTests
        tests/AlgorithmWorkerMetricsStateTests.cpp
    )

    target_link_libraries(AlgorithmWorkerMetricsStateTests
        PRIVATE
            AlgorithmConnector
    )

    add_test(
        NAME AlgorithmWorkerMetricsStateUnitTests
        COMMAND AlgorithmWorkerMetricsStateTests
    )

    add_executable(AlgorithmWorkerSubmissionTests
        tests/AlgorithmWorkerSubmissionTests.cpp
    )

    target_link_libraries(AlgorithmWorkerSubmissionTests
        PRIVATE
            AlgorithmConnector
    )

    add_test(
        NAME AlgorithmWorkerSubmissionUnitTests
        COMMAND AlgorithmWorkerSubmissionTests
    )

    add_executable(AlgorithmDispatcherTests
        tests/AlgorithmDispatcherTests.cpp
    )

    target_link_libraries(AlgorithmDispatcherTests
        PRIVATE
            AlgorithmConnector
    )

    add_test(
        NAME AlgorithmDispatcherUnitTests
        COMMAND AlgorithmDispatcherTests
    )

    add_executable(AlgorithmDispatcherExecutionTests
        tests/AlgorithmDispatcherExecutionTests.cpp
    )
    target_link_libraries(AlgorithmDispatcherExecutionTests PRIVATE AlgorithmConnector)
    add_test(NAME AlgorithmDispatcherExecutionUnitTests COMMAND AlgorithmDispatcherExecutionTests)

    add_executable(AlgorithmDispatcherConnectorReplacementTests
        tests/AlgorithmDispatcherConnectorReplacementTests.cpp
    )
    target_link_libraries(AlgorithmDispatcherConnectorReplacementTests PRIVATE AlgorithmConnector)
    add_test(NAME AlgorithmDispatcherConnectorReplacementUnitTests
        COMMAND AlgorithmDispatcherConnectorReplacementTests)
endif()

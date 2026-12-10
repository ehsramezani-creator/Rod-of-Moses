cmake_minimum_required(VERSION 3.25)

project(S01ToS02AcquiredFrameContract VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(OpenCV 4 REQUIRED COMPONENTS core)

add_library(S01ToS02AcquiredFrameContract STATIC
    src/AcquiredFrameV1.cpp
)

target_include_directories(S01ToS02AcquiredFrameContract
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(S01ToS02AcquiredFrameContract
    PUBLIC
        ${OpenCV_LIBS}
)

target_compile_features(S01ToS02AcquiredFrameContract PUBLIC cxx_std_20)

include(CTest)
if(BUILD_TESTING)
    add_executable(S01ToS02AcquiredFrameContractTests
        tests/AcquiredFrameContractTests.cpp
    )
    target_link_libraries(S01ToS02AcquiredFrameContractTests
        PRIVATE S01ToS02AcquiredFrameContract
    )
    add_test(
        NAME S01ToS02AcquiredFrameContractUnitTests
        COMMAND S01ToS02AcquiredFrameContractTests
    )
endif()


# Opt-in cross-stage probe and application-owned runtime-bridge tests. The
# contract library and its unit tests remain independently buildable when this option is disabled.
option(ROD_BUILD_S01_S02_RUNTIME_BRIDGE_TESTS
    "Build the test-only S01-to-S02 runtime bridge integration test" OFF)
if(BUILD_TESTING AND ROD_BUILD_S01_S02_RUNTIME_BRIDGE_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/../../comfile/common-module-code/frame-core"
        "${CMAKE_CURRENT_BINARY_DIR}/FrameCore")
    add_library(S01ToS02ContractPublisher STATIC
        "${CMAKE_CURRENT_SOURCE_DIR}/../../stages/s01-inputsource/b-sourcecoordinator/contract-publisher/src/S01ToS02ContractPublisher.cpp")
    target_include_directories(S01ToS02ContractPublisher PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/../../stages/s01-inputsource/b-sourcecoordinator/contract-publisher/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../comfile/common-module-code/frame-core/include")
    target_link_libraries(S01ToS02ContractPublisher PUBLIC
        FrameCore S01ToS02AcquiredFrameContract)
    target_compile_features(S01ToS02ContractPublisher PUBLIC cxx_std_20)
    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/../s02-to-s03"
        "${CMAKE_CURRENT_BINARY_DIR}/S02ToS03Contract")
    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/../../stages/s02-adaptor/a-adaptor"
        "${CMAKE_CURRENT_BINARY_DIR}/Adaptor")
    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/../../app/runtime-bridge"
        "${CMAKE_CURRENT_BINARY_DIR}/ApplicationRuntimeBridge")
    add_executable(S01S02RuntimeBridgeIntegrationTests
        tests/S01S02RuntimeBridgeIntegrationTests.cpp)
    target_link_libraries(S01S02RuntimeBridgeIntegrationTests PRIVATE
        S01ToS02ContractPublisher ApplicationRuntimeBridge AdaptorContractConsumer Qt6::Core)
    target_compile_features(S01S02RuntimeBridgeIntegrationTests PRIVATE cxx_std_20)
    add_test(NAME S01S02RuntimeBridgeIntegrationTests
        COMMAND S01S02RuntimeBridgeIntegrationTests)
endif()

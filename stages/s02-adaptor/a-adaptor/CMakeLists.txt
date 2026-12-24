cmake_minimum_required(VERSION 3.25)

project(Adaptor VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Core Widgets)

if(NOT TARGET FrameCore)
    message(FATAL_ERROR
        "Adaptor requires the FrameCore target. Add comfile/common-module-code/frame-core before Adaptor.")
endif()

if(NOT TARGET S01ToS02AcquiredFrameContract)
    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../contracts/s01-to-s02"
        "${CMAKE_CURRENT_BINARY_DIR}/S01ToS02Contract")
endif()

add_library(Adaptor STATIC
    include/Adaptor/FrameCoordinateTransform.h
    include/Adaptor/ProjectiveCoordinateTransform.h
    include/Adaptor/NormalizedFrame.h
    src/InputFrameAdapter.cpp
    src/ProcessingProfile.cpp
    src/AlgorithmInputSpec.cpp
    src/ProfileValidator.cpp
    src/FrameNormalizer.cpp
    src/TemporalController.cpp
    src/AdaptorProcessor.cpp

)

target_include_directories(Adaptor
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(Adaptor
    PUBLIC
        Qt6::Core

        FrameCore
)

target_compile_features(Adaptor PUBLIC cxx_std_20)

# The contract consumer is the S02-owned boundary adapter. It translates
# contract values into S02's internal FrameCore representation and keeps
# AdaptorProcessor private from the producer Stage.
add_library(AdaptorContractConsumer STATIC
    src/S01ToS02ContractConsumer.cpp
)
target_include_directories(AdaptorContractConsumer
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(AdaptorContractConsumer
    PUBLIC
        Adaptor
        S01ToS02AcquiredFrameContract
)
target_compile_features(AdaptorContractConsumer PUBLIC cxx_std_20)

# The Adaptor presentation belongs to S02. Consumers depend on this public UI
# target rather than compiling S02-owned GUI sources inside another Stage.
# S02-owned producer adapter: converts Adaptor internals into the versioned S02->S03 contract.
add_library(S02ToS03FramePublisher STATIC
    src/S02ToS03FramePublisher.cpp
    include/Adaptor/S02ToS03FramePublisher.h
)
target_include_directories(S02ToS03FramePublisher PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(S02ToS03FramePublisher PUBLIC Adaptor S02ToS03FrameContract)
target_compile_features(S02ToS03FramePublisher PUBLIC cxx_std_20)

add_library(AdaptorUi STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../gui/s02-adaptor/a-adaptor/src/AdaptorWindow.cpp"
)
target_include_directories(AdaptorUi
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../../gui/s02-adaptor/a-adaptor/include>"
)
target_link_libraries(AdaptorUi
    PUBLIC
        Adaptor
        Qt6::Widgets
)
target_compile_features(AdaptorUi PUBLIC cxx_std_20)

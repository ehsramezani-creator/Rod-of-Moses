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


include(CTest)
if(BUILD_TESTING)

    add_executable(S01ToS02ContractConsumerTests
        tests/S01ToS02ContractConsumerTests.cpp
    )
    target_link_libraries(S01ToS02ContractConsumerTests
        PRIVATE
            AdaptorContractConsumer
            FrameCore
    )
    target_compile_features(S01ToS02ContractConsumerTests PRIVATE cxx_std_20)
    add_test(
        NAME S01ToS02ContractConsumerUnitTests
        COMMAND S01ToS02ContractConsumerTests
    )

    add_executable(InputFrameAdapterTests
        tests/InputFrameAdapterTests.cpp
    )

    target_link_libraries(InputFrameAdapterTests
        PRIVATE
            Adaptor
            FrameCore
    )

    add_test(
        NAME InputFrameAdapterUnitTests
        COMMAND InputFrameAdapterTests
    )

    # Compile ProcessingProfile directly into its test executable. This keeps
    # the test independent of the Adaptor target's Qt and FrameCore linkage.
    add_executable(ProcessingProfileTests
        tests/ProcessingProfileTests.cpp
        src/ProcessingProfile.cpp
    )

    target_include_directories(ProcessingProfileTests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )

    target_compile_features(ProcessingProfileTests PRIVATE cxx_std_20)

    add_test(
        NAME ProcessingProfileUnitTests
        COMMAND ProcessingProfileTests
    )

    # Compile AlgorithmInputSpec directly so its contract tests remain
    # independent of Qt, FrameCore, and capture implementations.
    add_executable(AlgorithmInputSpecTests
        tests/AlgorithmInputSpecTests.cpp
        src/AlgorithmInputSpec.cpp
    )

    target_include_directories(AlgorithmInputSpecTests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )

    target_compile_features(AlgorithmInputSpecTests PRIVATE cxx_std_20)

    add_test(
        NAME AlgorithmInputSpecUnitTests
        COMMAND AlgorithmInputSpecTests
    )

    # Compile ProfileValidator directly to keep its contract tests independent
    # of Qt, FrameCore, and capture implementations.
    add_executable(ProfileValidatorTests
        tests/ProfileValidatorTests.cpp
        src/ProfileValidator.cpp
        src/ProcessingProfile.cpp
        src/AlgorithmInputSpec.cpp
    )

    target_include_directories(ProfileValidatorTests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )

    target_compile_features(ProfileValidatorTests PRIVATE cxx_std_20)

    add_test(
        NAME ProfileValidatorUnitTests
        COMMAND ProfileValidatorTests
    )

    # FrameNormalizer uses FrameCore's public OpenCV dependency but does not
    # require Qt or any capture-source implementation.
    add_executable(FrameNormalizerTests
        tests/FrameNormalizerTests.cpp
        src/FrameNormalizer.cpp
        src/ProcessingProfile.cpp
    )

    target_include_directories(FrameNormalizerTests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )

    target_link_libraries(FrameNormalizerTests PRIVATE FrameCore)
    target_compile_features(FrameNormalizerTests PRIVATE cxx_std_20)

    add_test(
        NAME FrameNormalizerUnitTests
        COMMAND FrameNormalizerTests
    )

    # Projective mapping is a pure geometry contract and has no Qt/OpenCV dependency.
    add_executable(ProjectiveCoordinateTransformTests
        tests/ProjectiveCoordinateTransformTests.cpp
    )
    target_include_directories(ProjectiveCoordinateTransformTests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_compile_features(ProjectiveCoordinateTransformTests PRIVATE cxx_std_20)
    add_test(
        NAME ProjectiveCoordinateTransformUnitTests
        COMMAND ProjectiveCoordinateTransformTests
    )

    # TemporalController is deterministic and independent of Qt/capture sources.
    add_executable(TemporalControllerTests
        tests/TemporalControllerTests.cpp
        src/TemporalController.cpp
        src/ProcessingProfile.cpp
    )

    target_include_directories(TemporalControllerTests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    )

    target_link_libraries(TemporalControllerTests PRIVATE FrameCore)
    target_compile_features(TemporalControllerTests PRIVATE cxx_std_20)

    add_test(
        NAME TemporalControllerUnitTests
        COMMAND TemporalControllerTests
    )

    # End-to-end Adaptor orchestration tests cover input acceptance, profile
    # validation, spatial normalization, temporal delivery and reconfiguration.
    add_executable(AdaptorProcessorTests
        tests/AdaptorProcessorTests.cpp
    )

    target_link_libraries(AdaptorProcessorTests
        PRIVATE
            Adaptor
            FrameCore
    )

    add_test(
        NAME AdaptorProcessorUnitTests
        COMMAND AdaptorProcessorTests
    )

    add_executable(S02ToS03FramePublisherTests
        tests/S02ToS03FramePublisherTests.cpp
    )
    target_link_libraries(S02ToS03FramePublisherTests PRIVATE S02ToS03FramePublisher)
    add_test(
        NAME S02ToS03FramePublisherUnitTests
        COMMAND S02ToS03FramePublisherTests
    )
endif()

cmake_minimum_required(VERSION 3.25)
project(InputSource VERSION 2.0.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc imgcodecs highgui videoio)
include(CTest)
option(ROD_ENABLE_RELEASE_DIAGNOSTIC_SYMBOLS
 "Emit PDB debug symbols for optimized MSVC Release builds during crash diagnosis" OFF)
if(MSVC AND ROD_ENABLE_RELEASE_DIAGNOSTIC_SYMBOLS)
 add_compile_options("$<$<CONFIG:Release>:/Zi>")
 add_link_options("$<$<CONFIG:Release>:/DEBUG:FULL>")
endif()
qt_standard_project_setup()
if(BUILD_TESTING)
 add_executable(AdaptorForwardingGateTests b-sourcecoordinator/tests/AdaptorForwardingGateTests.cpp)
 target_include_directories(AdaptorForwardingGateTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/src")
 target_compile_features(AdaptorForwardingGateTests PRIVATE cxx_std_20)
 add_test(NAME AdaptorForwardingGateUnitTests COMMAND AdaptorForwardingGateTests)
 add_executable(LifecycleTaskRunnerTests b-sourcecoordinator/tests/LifecycleTaskRunnerTests.cpp)
 target_include_directories(LifecycleTaskRunnerTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/src")
 target_link_libraries(LifecycleTaskRunnerTests PRIVATE Qt6::Core)
 target_compile_features(LifecycleTaskRunnerTests PRIVATE cxx_std_20)
 add_test(NAME LifecycleTaskRunnerUnitTests COMMAND LifecycleTaskRunnerTests)
endif()
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../comfile/common-module-code/frame-core" "${CMAKE_CURRENT_BINARY_DIR}/FrameCore")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/a-recorded" "${CMAKE_CURRENT_BINARY_DIR}/RecordedCapture")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/a-webcam" "${CMAKE_CURRENT_BINARY_DIR}/WebcamCapture")
if(WIN32)
 add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/a-direct" "${CMAKE_CURRENT_BINARY_DIR}/DirectCapture")
endif()
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/process-isolation" "${CMAKE_CURRENT_BINARY_DIR}/ProcessIsolation")

# S01-owned producer boundary: depends on FrameCore and the neutral contract,
# never on S02 implementation targets or headers.
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../contracts/s01-to-s02" "${CMAKE_CURRENT_BINARY_DIR}/S01ToS02Contract")
add_library(S01ToS02ContractPublisher STATIC
 b-sourcecoordinator/contract-publisher/src/S01ToS02ContractPublisher.cpp)
target_include_directories(S01ToS02ContractPublisher PUBLIC
 "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/contract-publisher/include"
 "${CMAKE_CURRENT_SOURCE_DIR}/../../comfile/common-module-code/frame-core/include")
target_link_libraries(S01ToS02ContractPublisher PUBLIC
 FrameCore S01ToS02AcquiredFrameContract)
target_compile_features(S01ToS02ContractPublisher PUBLIC cxx_std_20)
if(BUILD_TESTING)
 add_executable(S01ToS02ContractPublisherTests
  b-sourcecoordinator/contract-publisher/tests/S01ToS02ContractPublisherTests.cpp)
 target_link_libraries(S01ToS02ContractPublisherTests PRIVATE S01ToS02ContractPublisher)
 target_compile_features(S01ToS02ContractPublisherTests PRIVATE cxx_std_20)
 add_test(NAME S01ToS02ContractPublisherUnitTests COMMAND S01ToS02ContractPublisherTests)
endif()

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../s02-adaptor/a-adaptor" "${CMAKE_CURRENT_BINARY_DIR}/Adaptor")
if(WIN32)
 add_library(CapturePipeline STATIC b-sourcecoordinator/src/RecordedWorkerSession.cpp b-sourcecoordinator/src/CapturePipeline.cpp)
 target_include_directories(CapturePipeline PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../comfile/common-module-code/frame-core/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/process-isolation/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/../s02-adaptor/a-adaptor/include"
  ${OpenCV_INCLUDE_DIRS})
 target_link_libraries(CapturePipeline PUBLIC
  Qt6::Core FrameCore Adaptor CaptureWorkerAsyncController ${OpenCV_LIBS})
 target_compile_features(CapturePipeline PUBLIC cxx_std_20)
 target_compile_definitions(CapturePipeline PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
 if(BUILD_TESTING)
  add_executable(CapturePipelineIntegrationTests
   b-sourcecoordinator/process-isolation/tests/CapturePipelineIntegrationTests.cpp)
  target_link_libraries(CapturePipelineIntegrationTests PRIVATE CapturePipeline Qt6::Core ${OpenCV_LIBS})
  target_compile_features(CapturePipelineIntegrationTests PRIVATE cxx_std_20)
  add_dependencies(CapturePipelineIntegrationTests InputSourceWorker)
  add_custom_command(TARGET CapturePipelineIntegrationTests POST_BUILD
   COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "$<TARGET_FILE:InputSourceWorker>"
    "$<TARGET_FILE_DIR:CapturePipelineIntegrationTests>/InputSourceWorker.exe"
   VERBATIM)
  add_test(NAME CapturePipelineIntegrationTests COMMAND CapturePipelineIntegrationTests)
  set_tests_properties(CapturePipelineIntegrationTests PROPERTIES LABELS "windows;integration" TIMEOUT 90)

  add_executable(CapturePipelineLifecycleIntegrationTests
   b-sourcecoordinator/process-isolation/tests/CapturePipelineLifecycleIntegrationTests.cpp)
  target_link_libraries(CapturePipelineLifecycleIntegrationTests PRIVATE CapturePipeline Qt6::Core ${OpenCV_LIBS})
  target_compile_features(CapturePipelineLifecycleIntegrationTests PRIVATE cxx_std_20)
  add_dependencies(CapturePipelineLifecycleIntegrationTests InputSourceWorker)
  add_custom_command(TARGET CapturePipelineLifecycleIntegrationTests POST_BUILD
   COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "$<TARGET_FILE:InputSourceWorker>"
    "$<TARGET_FILE_DIR:CapturePipelineLifecycleIntegrationTests>/InputSourceWorker.exe"
   VERBATIM)
  add_test(NAME CapturePipelineLifecycleIntegrationTests COMMAND CapturePipelineLifecycleIntegrationTests)
  set_tests_properties(CapturePipelineLifecycleIntegrationTests PROPERTIES LABELS "windows;integration" TIMEOUT 120)

  add_executable(CapturePipelineSchedulingIntegrationTests
   b-sourcecoordinator/process-isolation/tests/CapturePipelineSchedulingIntegrationTests.cpp)
  target_link_libraries(CapturePipelineSchedulingIntegrationTests PRIVATE CapturePipeline Qt6::Core ${OpenCV_LIBS})
  target_compile_features(CapturePipelineSchedulingIntegrationTests PRIVATE cxx_std_20)
  add_dependencies(CapturePipelineSchedulingIntegrationTests InputSourceWorker)
  add_custom_command(TARGET CapturePipelineSchedulingIntegrationTests POST_BUILD
   COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "$<TARGET_FILE:InputSourceWorker>"
    "$<TARGET_FILE_DIR:CapturePipelineSchedulingIntegrationTests>/InputSourceWorker.exe"
   VERBATIM)
  add_test(NAME CapturePipelineSchedulingIntegrationTests COMMAND CapturePipelineSchedulingIntegrationTests)
  set_tests_properties(CapturePipelineSchedulingIntegrationTests PROPERTIES LABELS "windows;integration" TIMEOUT 90)

  add_executable(CapturePipelineFailureInjectionTests
   b-sourcecoordinator/process-isolation/tests/CapturePipelineFailureInjectionTests.cpp)
  target_link_libraries(CapturePipelineFailureInjectionTests PRIVATE CapturePipeline Qt6::Core ${OpenCV_LIBS})
  target_compile_features(CapturePipelineFailureInjectionTests PRIVATE cxx_std_20)
  add_test(NAME CapturePipelineFailureInjectionTests COMMAND CapturePipelineFailureInjectionTests)
  set_tests_properties(CapturePipelineFailureInjectionTests PROPERTIES LABELS "windows;integration" TIMEOUT 30)

  add_executable(CapturePipelineNoFrameYetIntegrationTests
   b-sourcecoordinator/process-isolation/tests/CapturePipelineNoFrameYetIntegrationTests.cpp)
  target_link_libraries(CapturePipelineNoFrameYetIntegrationTests PRIVATE CapturePipeline Qt6::Core ${OpenCV_LIBS})
  target_compile_features(CapturePipelineNoFrameYetIntegrationTests PRIVATE cxx_std_20)
  add_test(NAME CapturePipelineNoFrameYetIntegrationTests COMMAND CapturePipelineNoFrameYetIntegrationTests)
  set_tests_properties(CapturePipelineNoFrameYetIntegrationTests PROPERTIES LABELS "windows;integration" TIMEOUT 30)

  add_executable(CapturePipelinePendingSeekEofIntegrationTests
   b-sourcecoordinator/process-isolation/tests/CapturePipelinePendingSeekEofIntegrationTests.cpp)
  target_link_libraries(CapturePipelinePendingSeekEofIntegrationTests PRIVATE CapturePipeline Qt6::Core ${OpenCV_LIBS})
  target_compile_features(CapturePipelinePendingSeekEofIntegrationTests PRIVATE cxx_std_20)
  add_test(NAME CapturePipelinePendingSeekEofIntegrationTests COMMAND CapturePipelinePendingSeekEofIntegrationTests)
  set_tests_properties(CapturePipelinePendingSeekEofIntegrationTests PROPERTIES LABELS "windows;integration" TIMEOUT 30)
 endif()
endif()
add_library(InputSourceUi STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../gui/s01-inputsource/b-sourcecoordinator/main.cpp"
)
target_compile_definitions(InputSourceUi PRIVATE INPUTSOURCE_APP_VERSION="${PROJECT_VERSION}")
target_include_directories(InputSourceUi
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/../../gui/s01-inputsource/b-sourcecoordinator/include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/../../comfile/common-module-code/frame-core/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/a-webcam/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/a-recorded/include"
        ${OpenCV_INCLUDE_DIRS}
)
target_link_libraries(InputSourceUi
    PUBLIC
        Qt6::Widgets
        FrameCore
        WebcamCapture
        Adaptor
        AdaptorUi
        ${OpenCV_LIBS}
)
if(NOT WIN32)
    target_link_libraries(InputSourceUi PUBLIC RecordedCapture)
endif()
if(WIN32)
    target_include_directories(InputSourceUi PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/process-isolation/include"
    )
    target_link_libraries(InputSourceUi PUBLIC CapturePipeline)
    target_compile_definitions(InputSourceUi PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()
target_compile_features(InputSourceUi PUBLIC cxx_std_20)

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
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../s02-adaptor/a-adaptor" "${CMAKE_CURRENT_BINARY_DIR}/Adaptor")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../s03-algorithmintegration" "${CMAKE_CURRENT_BINARY_DIR}/AlgorithmIntegration")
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
if(BUILD_TESTING)
 add_executable(R26NonCooperativeLifecycleIntegrationTests b-sourcecoordinator/tests/R26NonCooperativeLifecycleIntegrationTests.cpp)
 target_include_directories(R26NonCooperativeLifecycleIntegrationTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/src" "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/tests/support" ${OpenCV_INCLUDE_DIRS})
 target_link_libraries(R26NonCooperativeLifecycleIntegrationTests PRIVATE Qt6::Core AlgorithmConnector ${OpenCV_LIBS})
 target_compile_features(R26NonCooperativeLifecycleIntegrationTests PRIVATE cxx_std_20)
 add_test(NAME R26NonCooperativeLifecycleIntegrationTests COMMAND R26NonCooperativeLifecycleIntegrationTests)
endif()
qt_add_executable(InputSourceApp
 ../../gui/s01-inputsource/b-sourcecoordinator/main.cpp
 ../../gui/s02-adaptor/a-adaptor/src/AdaptorWindow.cpp)
target_compile_definitions(InputSourceApp PRIVATE INPUTSOURCE_APP_VERSION="${PROJECT_VERSION}")
target_include_directories(InputSourceApp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../gui/s02-adaptor/a-adaptor/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../gui/s03-algorithmintegration/b-algorithmmanagement/include" "${CMAKE_CURRENT_SOURCE_DIR}/../../comfile/common-module-code/frame-core/include" "${CMAKE_CURRENT_SOURCE_DIR}/a-webcam/include" "${CMAKE_CURRENT_SOURCE_DIR}/a-recorded/include" "${CMAKE_CURRENT_SOURCE_DIR}/../s02-adaptor/a-adaptor/include" ${OpenCV_INCLUDE_DIRS})
target_link_libraries(InputSourceApp PRIVATE Qt6::Widgets FrameCore WebcamCapture Adaptor AlgorithmManagementUi ${OpenCV_LIBS})
if(NOT WIN32)
 target_link_libraries(InputSourceApp PRIVATE RecordedCapture)
endif()
if(WIN32)
  target_include_directories(InputSourceApp PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/process-isolation/include")
 target_link_libraries(InputSourceApp PRIVATE CapturePipeline)
 target_compile_definitions(InputSourceApp PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
 option(INPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT "Deploy standalone InputSourceApp package" ON)
 if(INPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT)
  add_dependencies(InputSourceApp InputSourceWorker)
  set(INPUTSOURCE_DEPLOY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/build-package/$<CONFIG>")
  # Pass the selected Visual Studio instance and toolset to the post-build
  # deployment script; cmake -P runs in a separate process and does not inherit
  # CMake configure-time variables automatically.
  set(INPUTSOURCE_VS_INSTALLATION_DIR "${CMAKE_GENERATOR_INSTANCE}")
  if(INPUTSOURCE_VS_INSTALLATION_DIR MATCHES "^([^,]+)")
   set(INPUTSOURCE_VS_INSTALLATION_DIR "${CMAKE_MATCH_1}")
  endif()
  add_custom_command(TARGET InputSourceApp POST_BUILD
   COMMAND "${CMAKE_COMMAND}" "-DAPP_DIR=$<TARGET_FILE_DIR:InputSourceApp>" "-DWORKER_SOURCE=$<TARGET_FILE:InputSourceWorker>" "-DPACKAGE_DIR=${INPUTSOURCE_DEPLOY_DIR}" "-DCONFIG=$<CONFIG>" "-DVS_INSTALLATION_DIR=${INPUTSOURCE_VS_INSTALLATION_DIR}" "-DVS_PLATFORM_TOOLSET=${CMAKE_VS_PLATFORM_TOOLSET}" "-DQT_PLUGIN_DIR=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<IF:$<CONFIG:Debug>,debug/,>Qt6/plugins" "-DQT_DLL_DIR=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<IF:$<CONFIG:Debug>,debug/bin,bin>" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeployWindows.cmake"
   VERBATIM COMMENT "Deploying standalone InputSourceApp and InputSourceWorker")
 endif()
endif()

cmake_minimum_required(VERSION 3.25)
project(InputSource VERSION 2.0.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc imgcodecs highgui videoio)
option(ROD_ENABLE_RELEASE_DIAGNOSTIC_SYMBOLS
 "Emit PDB debug symbols for optimized MSVC Release builds during crash diagnosis" OFF)
if(MSVC AND ROD_ENABLE_RELEASE_DIAGNOSTIC_SYMBOLS)
 add_compile_options("$<$<CONFIG:Release>:/Zi>")
 add_link_options("$<$<CONFIG:Release>:/DEBUG:FULL>")
endif()
qt_standard_project_setup()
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

if(WIN32)
 add_library(CapturePipeline STATIC b-sourcecoordinator/src/RecordedWorkerSession.cpp b-sourcecoordinator/src/CapturePipeline.cpp)
 target_include_directories(CapturePipeline PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../comfile/common-module-code/frame-core/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/process-isolation/include"
  ${OpenCV_INCLUDE_DIRS})
 target_link_libraries(CapturePipeline PUBLIC
  Qt6::Core FrameCore S01ToS02ContractPublisher CaptureWorkerAsyncController ${OpenCV_LIBS})
 target_compile_features(CapturePipeline PUBLIC cxx_std_20)
 target_compile_definitions(CapturePipeline PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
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
        "${CMAKE_CURRENT_SOURCE_DIR}/b-sourcecoordinator/src"
        ${OpenCV_INCLUDE_DIRS}
)
target_link_libraries(InputSourceUi
    PUBLIC
        Qt6::Widgets
        FrameCore
        WebcamCapture
        S01ToS02ContractPublisher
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

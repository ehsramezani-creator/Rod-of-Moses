cmake_minimum_required(VERSION 3.25)
project(CaptureProcessIsolation VERSION 1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(CaptureWorkerProtocol STATIC src/CaptureWorkerProtocol.cpp)
target_include_directories(CaptureWorkerProtocol PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(CaptureWorkerProtocol PUBLIC cxx_std_20)

if(BUILD_TESTING)
    add_executable(CaptureWorkerProtocolTests tests/CaptureWorkerProtocolTests.cpp)
    target_link_libraries(CaptureWorkerProtocolTests PRIVATE CaptureWorkerProtocol)
    target_compile_features(CaptureWorkerProtocolTests PRIVATE cxx_std_20)
    add_test(NAME CaptureWorkerProtocolUnitTests COMMAND CaptureWorkerProtocolTests)
endif()

if(WIN32)
    add_library(CaptureWorkerProcess STATIC
        src/WindowsWorkerProcess.cpp
        src/WindowsNamedPipe.cpp
        src/CaptureProcessSupervisor.cpp
    )
    target_include_directories(CaptureWorkerProcess PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    )
    target_link_libraries(CaptureWorkerProcess PUBLIC CaptureWorkerProtocol PRIVATE advapi32 ole32)
    target_compile_features(CaptureWorkerProcess PUBLIC cxx_std_20)
    target_compile_definitions(CaptureWorkerProcess PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    if(BUILD_TESTING)
        target_compile_definitions(CaptureWorkerProcess PUBLIC CAPTUREIPC_ENABLE_TEST_HOOKS)
    endif()

    add_executable(InputSourceWorker src/InputSourceWorker.cpp)
    target_link_libraries(InputSourceWorker PRIVATE CaptureWorkerProcess)
    target_compile_features(InputSourceWorker PRIVATE cxx_std_20)
    target_compile_definitions(InputSourceWorker PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

    if(BUILD_TESTING)
        add_executable(CaptureWorkerTestChild tests/CaptureWorkerTestChild.cpp)
        target_link_libraries(CaptureWorkerTestChild PRIVATE CaptureWorkerProcess)
        target_compile_features(CaptureWorkerTestChild PRIVATE cxx_std_20)

        add_executable(CaptureWorkerProcessTests tests/CaptureWorkerProcessTests.cpp)
        target_link_libraries(CaptureWorkerProcessTests PRIVATE CaptureWorkerProcess)
        target_compile_features(CaptureWorkerProcessTests PRIVATE cxx_std_20)
        add_dependencies(CaptureWorkerProcessTests CaptureWorkerTestChild)
        add_test(NAME CaptureWorkerProcessUnitTests COMMAND CaptureWorkerProcessTests "$<TARGET_FILE:CaptureWorkerTestChild>")

        add_executable(CaptureWorkerHostTests tests/CaptureWorkerHostTests.cpp)
        target_link_libraries(CaptureWorkerHostTests PRIVATE CaptureWorkerProcess)
        target_compile_features(CaptureWorkerHostTests PRIVATE cxx_std_20)
        add_dependencies(CaptureWorkerHostTests InputSourceWorker)
        add_test(NAME CaptureWorkerHostUnitTests COMMAND CaptureWorkerHostTests "$<TARGET_FILE:InputSourceWorker>")

        add_executable(CaptureWorkerFaultChild tests/CaptureWorkerFaultChild.cpp)
        target_link_libraries(CaptureWorkerFaultChild PRIVATE CaptureWorkerProcess)
        target_compile_features(CaptureWorkerFaultChild PRIVATE cxx_std_20)

        add_executable(CaptureProcessSupervisorTests tests/CaptureProcessSupervisorTests.cpp)
        target_link_libraries(CaptureProcessSupervisorTests PRIVATE CaptureWorkerProcess)
        target_compile_features(CaptureProcessSupervisorTests PRIVATE cxx_std_20)
        add_dependencies(CaptureProcessSupervisorTests InputSourceWorker CaptureWorkerFaultChild)
        add_test(NAME CaptureProcessSupervisorUnitTests COMMAND CaptureProcessSupervisorTests
            "$<TARGET_FILE:InputSourceWorker>" "$<TARGET_FILE:CaptureWorkerFaultChild>")
    endif()
endif()

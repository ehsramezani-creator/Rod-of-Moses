if(NOT TARGET FrameCore OR NOT TARGET RecordedCapture OR NOT TARGET WebcamCapture)
    message(FATAL_ERROR
        "B-Common/ProcessIsolation requires FrameCore, RecordedCapture, and WebcamCapture. "
        "The 01-InputSource parent must add these targets first."
    )
endif()

add_library(CaptureWorkerProtocol STATIC src/CaptureWorkerProtocol.cpp)
target_include_directories(CaptureWorkerProtocol
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_compile_features(CaptureWorkerProtocol PUBLIC cxx_std_20)

add_library(CaptureWorkerSourceFactory STATIC src/CaptureWorkerSourceFactory.cpp)
target_include_directories(CaptureWorkerSourceFactory
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(CaptureWorkerSourceFactory
    PUBLIC
        CaptureWorkerProtocol
        RecordedCapture
        WebcamCapture
)
if(WIN32)
    if(NOT TARGET DirectCapture)
        message(FATAL_ERROR "The Windows worker requires the A-Direct DirectCapture target.")
    endif()
    target_link_libraries(CaptureWorkerSourceFactory PUBLIC DirectCapture)
endif()
target_compile_features(CaptureWorkerSourceFactory PUBLIC cxx_std_20)

if(BUILD_TESTING)
    add_executable(CaptureWorkerProtocolTests tests/CaptureWorkerProtocolTests.cpp)
    target_link_libraries(CaptureWorkerProtocolTests PRIVATE CaptureWorkerProtocol)
    target_compile_features(CaptureWorkerProtocolTests PRIVATE cxx_std_20)
    add_test(NAME CaptureWorkerProtocolUnitTests COMMAND CaptureWorkerProtocolTests)

    add_executable(CaptureWorkerSourceFactoryTests tests/CaptureWorkerSourceFactoryTests.cpp)
    target_link_libraries(CaptureWorkerSourceFactoryTests PRIVATE CaptureWorkerSourceFactory)
    target_compile_features(CaptureWorkerSourceFactoryTests PRIVATE cxx_std_20)
    add_test(NAME CaptureWorkerSourceFactoryUnitTests COMMAND CaptureWorkerSourceFactoryTests)
endif()

if(WIN32)
    add_library(CaptureWorkerProcess STATIC
        src/WindowsWorkerProcess.cpp
        src/WindowsNamedPipe.cpp
        src/CaptureProcessSupervisor.cpp
    )
    target_include_directories(CaptureWorkerProcess
        PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    )
    target_link_libraries(CaptureWorkerProcess
        PUBLIC CaptureWorkerProtocol
        PRIVATE advapi32 ole32
    )
    target_compile_features(CaptureWorkerProcess PUBLIC cxx_std_20)
    target_compile_definitions(CaptureWorkerProcess
        PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
    )

    if(BUILD_TESTING)
        target_compile_definitions(CaptureWorkerProcess PUBLIC CAPTUREIPC_ENABLE_TEST_HOOKS)
    endif()

    add_executable(InputSourceWorker src/InputSourceWorker.cpp)
    target_link_libraries(InputSourceWorker
        PRIVATE CaptureWorkerProcess CaptureWorkerSourceFactory ${OpenCV_LIBS}
    )
    target_compile_features(InputSourceWorker PRIVATE cxx_std_20)
    target_compile_definitions(InputSourceWorker
        PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
    )

    add_library(CaptureWorkerAsyncController STATIC src/CaptureProcessAsyncController.cpp)
    target_include_directories(CaptureWorkerAsyncController
        PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../src"
    )
    target_link_libraries(CaptureWorkerAsyncController
        PUBLIC CaptureWorkerProcess Qt6::Core
    )
    target_compile_features(CaptureWorkerAsyncController PUBLIC cxx_std_20)

    if(BUILD_TESTING)
        add_executable(CaptureWorkerTestChild tests/CaptureWorkerTestChild.cpp)
        target_link_libraries(CaptureWorkerTestChild PRIVATE CaptureWorkerProcess)
        target_compile_features(CaptureWorkerTestChild PRIVATE cxx_std_20)

        add_executable(CaptureWorkerProcessTests tests/CaptureWorkerProcessTests.cpp)
        target_link_libraries(CaptureWorkerProcessTests PRIVATE CaptureWorkerProcess)
        target_compile_features(CaptureWorkerProcessTests PRIVATE cxx_std_20)
        add_dependencies(CaptureWorkerProcessTests CaptureWorkerTestChild)
        add_test(
            NAME CaptureWorkerProcessUnitTests
            COMMAND CaptureWorkerProcessTests "$<TARGET_FILE:CaptureWorkerTestChild>"
        )

        add_executable(CaptureWorkerHostTests tests/CaptureWorkerHostTests.cpp)
        target_link_libraries(CaptureWorkerHostTests PRIVATE CaptureWorkerProcess)
        target_compile_features(CaptureWorkerHostTests PRIVATE cxx_std_20)
        add_dependencies(CaptureWorkerHostTests InputSourceWorker)
        add_test(
            NAME CaptureWorkerHostUnitTests
            COMMAND CaptureWorkerHostTests "$<TARGET_FILE:InputSourceWorker>"
        )

        add_executable(CaptureWorkerFaultChild tests/CaptureWorkerFaultChild.cpp)
        target_link_libraries(CaptureWorkerFaultChild PRIVATE CaptureWorkerProcess)
        target_compile_features(CaptureWorkerFaultChild PRIVATE cxx_std_20)

        add_executable(CaptureProcessSupervisorTests tests/CaptureProcessSupervisorTests.cpp)
        target_link_libraries(CaptureProcessSupervisorTests
            PRIVATE CaptureWorkerProcess RecordedCapture ${OpenCV_LIBS}
        )
        target_compile_features(CaptureProcessSupervisorTests PRIVATE cxx_std_20)
        add_dependencies(CaptureProcessSupervisorTests InputSourceWorker CaptureWorkerFaultChild)
        add_test(
            NAME CaptureProcessSupervisorUnitTests
            COMMAND CaptureProcessSupervisorTests
                "$<TARGET_FILE:InputSourceWorker>"
                "$<TARGET_FILE:CaptureWorkerFaultChild>"
        )

        add_executable(CaptureProcessAsyncControllerTests
            tests/CaptureProcessAsyncControllerTests.cpp
        )
        target_include_directories(CaptureProcessAsyncControllerTests
            PRIVATE ${OpenCV_INCLUDE_DIRS}
        )
        target_link_libraries(CaptureProcessAsyncControllerTests
            PRIVATE CaptureWorkerAsyncController RecordedCapture ${OpenCV_LIBS}
        )
        target_compile_features(CaptureProcessAsyncControllerTests PRIVATE cxx_std_20)
        add_dependencies(CaptureProcessAsyncControllerTests InputSourceWorker)
        add_test(
            NAME CaptureProcessAsyncControllerIntegrationTests
            COMMAND CaptureProcessAsyncControllerTests "$<TARGET_FILE:InputSourceWorker>"
        )

        add_executable(RecordedWorkerSessionTests
            ../src/RecordedWorkerSession.cpp
            ../tests/RecordedWorkerSessionTests.cpp
        )
        target_include_directories(RecordedWorkerSessionTests
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/../src"
                "${CMAKE_CURRENT_SOURCE_DIR}/../../B-FrameCore/include"
                "${CMAKE_CURRENT_SOURCE_DIR}/../../A-Recorded/include"
                "${CMAKE_CURRENT_SOURCE_DIR}/include"
                ${OpenCV_INCLUDE_DIRS}
        )
        target_link_libraries(RecordedWorkerSessionTests
            PRIVATE CaptureWorkerAsyncController Qt6::Core ${OpenCV_LIBS}
        )
        target_compile_features(RecordedWorkerSessionTests PRIVATE cxx_std_20)
        add_dependencies(RecordedWorkerSessionTests InputSourceWorker)
        add_test(
            NAME RecordedWorkerSessionIntegrationTests
            COMMAND RecordedWorkerSessionTests "$<TARGET_FILE:InputSourceWorker>"
        )
    endif()
endif()

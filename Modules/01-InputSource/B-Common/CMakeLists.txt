add_subdirectory(ProcessIsolation)

# These tests exercise B-Common utilities that do not require the Adaptor.
if(BUILD_TESTING)
    add_executable(AdaptorForwardingGateTests
        tests/AdaptorForwardingGateTests.cpp
    )
    target_include_directories(AdaptorForwardingGateTests
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_features(AdaptorForwardingGateTests PRIVATE cxx_std_20)
    add_test(
        NAME AdaptorForwardingGateUnitTests
        COMMAND AdaptorForwardingGateTests
    )

    add_executable(LifecycleTaskRunnerTests
        tests/LifecycleTaskRunnerTests.cpp
    )
    target_include_directories(LifecycleTaskRunnerTests
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(LifecycleTaskRunnerTests PRIVATE Qt6::Core)
    target_compile_features(LifecycleTaskRunnerTests PRIVATE cxx_std_20)
    add_test(
        NAME LifecycleTaskRunnerUnitTests
        COMMAND LifecycleTaskRunnerTests
    )
endif()

# CapturePipeline is the Windows orchestration and Adaptor handoff boundary.
# Keep the worker/process layer buildable without importing Adaptor into v3.
if(WIN32 AND TARGET Adaptor)
    add_library(CapturePipeline STATIC
        src/RecordedWorkerSession.cpp
        src/CapturePipeline.cpp
    )
    target_include_directories(CapturePipeline
        PUBLIC
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
            "${CMAKE_CURRENT_SOURCE_DIR}/ProcessIsolation/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/../B-FrameCore/include"
            ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(CapturePipeline
        PUBLIC
            Qt6::Core
            FrameCore
            Adaptor
            CaptureWorkerAsyncController
            ${OpenCV_LIBS}
    )
    target_compile_features(CapturePipeline PUBLIC cxx_std_20)
    target_compile_definitions(CapturePipeline
        PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
    )

    if(BUILD_TESTING)
        foreach(test_name IN ITEMS
            CapturePipelineIntegration
            CapturePipelineLifecycleIntegration
            CapturePipelineSchedulingIntegration
        )
            if(test_name STREQUAL "CapturePipelineIntegration")
                set(test_source ProcessIsolation/tests/CapturePipelineIntegrationTests.cpp)
                set(test_target CapturePipelineIntegrationTests)
                set(test_label CapturePipelineIntegrationTests)
                set(test_timeout 90)
            elseif(test_name STREQUAL "CapturePipelineLifecycleIntegration")
                set(test_source ProcessIsolation/tests/CapturePipelineLifecycleIntegrationTests.cpp)
                set(test_target CapturePipelineLifecycleIntegrationTests)
                set(test_label CapturePipelineLifecycleIntegrationTests)
                set(test_timeout 120)
            else()
                set(test_source ProcessIsolation/tests/CapturePipelineSchedulingIntegrationTests.cpp)
                set(test_target CapturePipelineSchedulingIntegrationTests)
                set(test_label CapturePipelineSchedulingIntegrationTests)
                set(test_timeout 90)
            endif()

            add_executable(${test_target} ${test_source})
            target_link_libraries(${test_target}
                PRIVATE CapturePipeline Qt6::Core ${OpenCV_LIBS}
            )
            target_compile_features(${test_target} PRIVATE cxx_std_20)
            add_dependencies(${test_target} InputSourceWorker)
            add_custom_command(TARGET ${test_target} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:InputSourceWorker>"
                    "$<TARGET_FILE_DIR:${test_target}>/InputSourceWorker.exe"
                VERBATIM
            )
            add_test(NAME ${test_label} COMMAND ${test_target})
            set_tests_properties(${test_label}
                PROPERTIES LABELS "windows;integration" TIMEOUT ${test_timeout}
            )
        endforeach()

        add_executable(CapturePipelineFailureInjectionTests
            ProcessIsolation/tests/CapturePipelineFailureInjectionTests.cpp
        )
        target_link_libraries(CapturePipelineFailureInjectionTests
            PRIVATE CapturePipeline Qt6::Core ${OpenCV_LIBS}
        )
        target_compile_features(CapturePipelineFailureInjectionTests PRIVATE cxx_std_20)
        add_test(
            NAME CapturePipelineFailureInjectionTests
            COMMAND CapturePipelineFailureInjectionTests
        )
        set_tests_properties(CapturePipelineFailureInjectionTests
            PROPERTIES LABELS "windows;integration" TIMEOUT 30
        )

        add_executable(CapturePipelineNoFrameYetIntegrationTests
            ProcessIsolation/tests/CapturePipelineNoFrameYetIntegrationTests.cpp
        )
        target_link_libraries(CapturePipelineNoFrameYetIntegrationTests
            PRIVATE CapturePipeline Qt6::Core ${OpenCV_LIBS}
        )
        target_compile_features(CapturePipelineNoFrameYetIntegrationTests PRIVATE cxx_std_20)
        add_test(
            NAME CapturePipelineNoFrameYetIntegrationTests
            COMMAND CapturePipelineNoFrameYetIntegrationTests
        )
        set_tests_properties(CapturePipelineNoFrameYetIntegrationTests
            PROPERTIES LABELS "windows;integration" TIMEOUT 30
        )

        add_executable(CapturePipelinePendingSeekEofIntegrationTests
            ProcessIsolation/tests/CapturePipelinePendingSeekEofIntegrationTests.cpp
        )
        target_link_libraries(CapturePipelinePendingSeekEofIntegrationTests
            PRIVATE CapturePipeline Qt6::Core ${OpenCV_LIBS}
        )
        target_compile_features(CapturePipelinePendingSeekEofIntegrationTests PRIVATE cxx_std_20)
        add_test(
            NAME CapturePipelinePendingSeekEofIntegrationTests
            COMMAND CapturePipelinePendingSeekEofIntegrationTests
        )
        set_tests_properties(CapturePipelinePendingSeekEofIntegrationTests
            PROPERTIES LABELS "windows;integration" TIMEOUT 30
        )
    endif()
endif()

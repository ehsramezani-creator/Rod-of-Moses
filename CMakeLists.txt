cmake_minimum_required(VERSION 3.25)

# The repository root is the application composition layer. Individual
# Stages expose their own targets and do not construct non-adjacent Stages.
project(RodOfMosesV31 VERSION 3.1.0 LANGUAGES CXX)

include(CTest)

# This temporary branch removes test sources and disables all test targets.
set(BUILD_TESTING OFF CACHE BOOL "Disable tests on the mini cleanup branch" FORCE)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
qt_standard_project_setup()

add_subdirectory(stages/s01-inputsource)
add_subdirectory(contracts/s02-to-s03)
add_subdirectory(stages/s02-adaptor/a-adaptor)
add_subdirectory(app/runtime-bridge)
add_subdirectory(stages/s03-algorithmintegration)

qt_add_executable(InputSourceApp
    app/desktop/main.cpp
)
target_compile_features(InputSourceApp PRIVATE cxx_std_20)
target_link_libraries(InputSourceApp
    PRIVATE
        Qt6::Widgets
        InputSourceUi
        AlgorithmManagementUi
        ApplicationRuntimeBridge
        AdaptorContractConsumer
        AdaptorUi
        S02ToS03FramePublisher
        AlgorithmManagement
        TemplateMatching
)

if(BUILD_TESTING)
    add_executable(S02ToS03TemplateMatchingIntegrationTests
        tests/integration/S02ToS03TemplateMatchingTests.cpp
    )
    target_link_libraries(S02ToS03TemplateMatchingIntegrationTests
        PRIVATE S02ToS03FramePublisher TemplateMatching
    )
    add_test(
        NAME S02ToS03TemplateMatchingIntegrationTests
        COMMAND S02ToS03TemplateMatchingIntegrationTests
    )
endif()

if(WIN32)
    target_compile_definitions(InputSourceApp PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    option(INPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT "Deploy standalone InputSourceApp package" ON)
    if(INPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT)
        add_dependencies(InputSourceApp InputSourceWorker)
        set(INPUTSOURCE_DEPLOY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/stages/s01-inputsource/build-package/$<CONFIG>")
        set(INPUTSOURCE_VS_INSTALLATION_DIR "${CMAKE_GENERATOR_INSTANCE}")
        if(INPUTSOURCE_VS_INSTALLATION_DIR MATCHES "^([^,]+)")
            set(INPUTSOURCE_VS_INSTALLATION_DIR "${CMAKE_MATCH_1}")
        endif()
        add_custom_command(TARGET InputSourceApp POST_BUILD
            COMMAND "${CMAKE_COMMAND}"
                "-DAPP_DIR=$<TARGET_FILE_DIR:InputSourceApp>"
                "-DWORKER_SOURCE=$<TARGET_FILE:InputSourceWorker>"
                "-DPACKAGE_DIR=${INPUTSOURCE_DEPLOY_DIR}"
                "-DCONFIG=$<CONFIG>"
                "-DVS_INSTALLATION_DIR=${INPUTSOURCE_VS_INSTALLATION_DIR}"
                "-DVS_PLATFORM_TOOLSET=${CMAKE_VS_PLATFORM_TOOLSET}"
                "-DQT_PLUGIN_DIR=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<IF:$<CONFIG:Debug>,debug/,>Qt6/plugins"
                "-DQT_DLL_DIR=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<IF:$<CONFIG:Debug>,debug/bin,bin>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/stages/s01-inputsource/cmake/DeployWindows.cmake"
            VERBATIM
            COMMENT "Deploying standalone InputSourceApp and InputSourceWorker"
        )
    endif()
endif()

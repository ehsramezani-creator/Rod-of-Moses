cmake_minimum_required(VERSION 3.25)

project(InputSource VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
find_package(OpenCV 4 REQUIRED COMPONENTS
    core
    imgproc
    imgcodecs
    highgui
    videoio
)

include(CTest)
qt_standard_project_setup()

if(BUILD_TESTING)
    add_executable(AdaptorForwardingGateTests tests/AdaptorForwardingGateTests.cpp)
    target_include_directories(AdaptorForwardingGateTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(AdaptorForwardingGateTests PRIVATE cxx_std_20)
    add_test(NAME AdaptorForwardingGateUnitTests COMMAND AdaptorForwardingGateTests)

    add_executable(LifecycleTaskRunnerTests tests/LifecycleTaskRunnerTests.cpp)
    target_include_directories(LifecycleTaskRunnerTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(LifecycleTaskRunnerTests PRIVATE Qt6::Core)
    target_compile_features(LifecycleTaskRunnerTests PRIVATE cxx_std_20)
    add_test(NAME LifecycleTaskRunnerUnitTests COMMAND LifecycleTaskRunnerTests)
endif()

add_subdirectory(FrameCore)
add_subdirectory(WebcamCapture)
add_subdirectory(RecordedCapture)

if(WIN32)
    add_subdirectory(DirectCapture)
endif()

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Adaptor"
                 "${CMAKE_CURRENT_BINARY_DIR}/Adaptor")

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../AlgorithmConnector"
                 "${CMAKE_CURRENT_BINARY_DIR}/AlgorithmConnector")

if(BUILD_TESTING)
    add_executable(R26NonCooperativeLifecycleIntegrationTests
        tests/R26NonCooperativeLifecycleIntegrationTests.cpp
    )
    target_include_directories(R26NonCooperativeLifecycleIntegrationTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(R26NonCooperativeLifecycleIntegrationTests PRIVATE
        Qt6::Core
        AlgorithmConnector
        ${OpenCV_LIBS}
    )
    target_compile_features(R26NonCooperativeLifecycleIntegrationTests PRIVATE cxx_std_20)
    add_test(
        NAME R26NonCooperativeLifecycleIntegrationTests
        COMMAND R26NonCooperativeLifecycleIntegrationTests
    )
endif()

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/AlgorithmManagement")

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/TemplateMatching")

qt_add_executable(InputSourceApp
    src/main.cpp
)

target_compile_definitions(InputSourceApp PRIVATE
    INPUTSOURCE_APP_VERSION="${PROJECT_VERSION}"
)

option(INPUTSOURCE_ENABLE_R26_TEST_HOOKS
    "Enable the opt-in non-cooperative R-26 GUI lifecycle probe"
    OFF
)
if(INPUTSOURCE_ENABLE_R26_TEST_HOOKS)
    target_compile_definitions(InputSourceApp PRIVATE INPUTSOURCE_ENABLE_R26_TEST_HOOKS=1)
endif()

target_include_directories(InputSourceApp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/FrameCore/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/WebcamCapture/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/RecordedCapture/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../Adaptor/include"
    ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(InputSourceApp PRIVATE
    Qt6::Widgets
    FrameCore
    WebcamCapture
    RecordedCapture
    Adaptor
    AlgorithmConnector
    AlgorithmManagement
    TemplateMatching
    ${OpenCV_LIBS}
)

if(WIN32)
    target_include_directories(InputSourceApp PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/DirectCapture/include"
    )

    target_link_libraries(InputSourceApp PRIVATE
        DirectCapture
    )

    target_compile_definitions(InputSourceApp PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )

    option(INPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT
        "Deploy standalone InputSourceApp package"
        ON
    )

    if(INPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT)
        set(INPUTSOURCE_DEPLOY_DIR
            "${CMAKE_CURRENT_SOURCE_DIR}/build-package/$<CONFIG>"
        )

        add_custom_command(TARGET InputSourceApp POST_BUILD
            COMMAND "${CMAKE_COMMAND}"
                "-DAPP_DIR=$<TARGET_FILE_DIR:InputSourceApp>"
                "-DPACKAGE_DIR=${INPUTSOURCE_DEPLOY_DIR}"
                "-DCONFIG=$<CONFIG>"
                "-DQT_PLUGIN_DIR=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<IF:$<CONFIG:Debug>,debug/,>Qt6/plugins"
                "-DQT_DLL_DIR=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<IF:$<CONFIG:Debug>,debug/bin,bin>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeployWindows.cmake"
            VERBATIM
            COMMENT "Deploying standalone InputSourceApp"
        )
    endif()
endif()
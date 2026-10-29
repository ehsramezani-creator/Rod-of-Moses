cmake_minimum_required(VERSION 3.25)

project(InputSource VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(OpenCV 4 REQUIRED COMPONENTS
    core
    imgproc
    highgui
    videoio
)

include(CTest)
qt_standard_project_setup()

# Shared frame representation and processing.
add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/FrameCore"
    "${CMAKE_CURRENT_BINARY_DIR}/FrameCore"
)

# Webcam input.
add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/WebcamCapture"
    "${CMAKE_CURRENT_BINARY_DIR}/WebcamCapture"
)

# Recorded-video input.
add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/RecordedCapture"
    "${CMAKE_CURRENT_BINARY_DIR}/RecordedCapture"
)

# Windows Graphics Capture is available only on Windows.
if(WIN32)
    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/DirectCapture"
        "${CMAKE_CURRENT_BINARY_DIR}/DirectCapture"
    )
endif()

# Keep Adaptor an independent module.
add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../Adaptor"
    "${CMAKE_CURRENT_BINARY_DIR}/Adaptor"
)

# Main input-source GUI.
qt_add_executable(InputSourceApp
    src/main.cpp
)

target_include_directories(InputSourceApp
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/FrameCore/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/WebcamCapture/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/RecordedCapture/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Adaptor/include"
        ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(InputSourceApp
    PRIVATE
        Qt6::Widgets
        FrameCore
        WebcamCapture
        RecordedCapture
        Adaptor
        ${OpenCV_LIBS}
)

if(WIN32)
    target_include_directories(InputSourceApp
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/DirectCapture/include"
    )

    target_link_libraries(InputSourceApp
        PRIVATE
            DirectCapture
    )

    target_compile_definitions(InputSourceApp
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )

    # Deployment is opt-in to protect the existing Lib/Windows package.
    option(INPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT
        "Deploy InputSourceApp to InputSource/build-package after building"
        OFF
    )

    if(INPUTSOURCE_ENABLE_WINDOWS_DEPLOYMENT)
        get_filename_component(INPUTSOURCE_DEPLOY_DIR
            "${CMAKE_CURRENT_SOURCE_DIR}/build-package"
            ABSOLUTE
        )

        set(INPUTSOURCE_QT_PLUGIN
            "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/Qt6/plugins/platforms/qwindows.dll"
        )

        add_custom_command(TARGET InputSourceApp POST_BUILD
            COMMAND "${CMAKE_COMMAND}"
                "-DAPP_DIR=$<TARGET_FILE_DIR:InputSourceApp>"
                "-DPACKAGE_DIR=${INPUTSOURCE_DEPLOY_DIR}"
                "-DQT_PLUGIN_SOURCE=${INPUTSOURCE_QT_PLUGIN}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeployWindows.cmake"
            VERBATIM
            COMMENT "Deploying InputSourceApp to InputSource/build-package"
        )
    endif()
endif()

cmake_minimum_required(VERSION 3.25)

# Algorithm integration consumes the public Adaptor and FrameCore contracts.
if(NOT TARGET FrameCore OR NOT TARGET Adaptor)
    message(FATAL_ERROR
        "Algorithm integration requires FrameCore and Adaptor targets from s01/s02.")
endif()

add_subdirectory(a-algorithmconnector
    "${CMAKE_CURRENT_BINARY_DIR}/AlgorithmConnector")
add_subdirectory(b-algorithmmanagement
    "${CMAKE_CURRENT_BINARY_DIR}/AlgorithmManagement")
add_subdirectory(c-templatematching
    "${CMAKE_CURRENT_BINARY_DIR}/TemplateMatching")

# Presentation-only window shell. Its source/header live under repository gui/.
add_library(AlgorithmManagementUi STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../gui/s03-algorithmintegration/b-algorithmmanagement/src/AlgorithmManagementWindow.cpp"
)
target_include_directories(AlgorithmManagementUi
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/../../gui/s03-algorithmintegration/b-algorithmmanagement/include"
)
target_link_libraries(AlgorithmManagementUi PUBLIC Qt6::Widgets)
target_compile_features(AlgorithmManagementUi PUBLIC cxx_std_20)

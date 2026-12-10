cmake_minimum_required(VERSION 3.25)

# S03 consumes only the versioned cross-stage contract, never S02 implementation targets.
if(NOT TARGET S02ToS03FrameContract)
    message(FATAL_ERROR "Algorithm integration requires the S02ToS03FrameContract target.")
endif()

add_subdirectory(a-algorithmconnector "${CMAKE_CURRENT_BINARY_DIR}/AlgorithmConnector")
add_subdirectory(b-algorithmmanagement "${CMAKE_CURRENT_BINARY_DIR}/AlgorithmManagement")
add_subdirectory(c-templatematching "${CMAKE_CURRENT_BINARY_DIR}/TemplateMatching")

# Presentation-only window shell. Its source/header live under repository gui/.
add_library(AlgorithmManagementUi STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../gui/s03-algorithmintegration/b-algorithmmanagement/src/AlgorithmManagementWindow.cpp"
)
target_include_directories(AlgorithmManagementUi PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../gui/s03-algorithmintegration/b-algorithmmanagement/include"
)
target_link_libraries(AlgorithmManagementUi PUBLIC Qt6::Widgets AlgorithmManagement TemplateMatching)
target_compile_features(AlgorithmManagementUi PUBLIC cxx_std_20)

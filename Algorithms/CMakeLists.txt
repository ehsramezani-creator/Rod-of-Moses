# Independent algorithm subsystem. Dependencies are supplied by the parent
# application project: FrameCore, Adaptor, Qt6 and OpenCV.
if(NOT TARGET FrameCore OR NOT TARGET Adaptor)
    message(FATAL_ERROR "Algorithms requires FrameCore and Adaptor targets from the parent project.")
endif()

add_subdirectory(AlgorithmConnector
    "${CMAKE_CURRENT_BINARY_DIR}/AlgorithmConnector")
add_subdirectory(AlgorithmManagement
    "${CMAKE_CURRENT_BINARY_DIR}/AlgorithmManagement")
add_subdirectory(TemplateMatching
    "${CMAKE_CURRENT_BINARY_DIR}/TemplateMatching")

add_library(AlgorithmManagement STATIC
    src/AlgorithmRegistry.cpp
    src/AlgorithmManager.cpp
    src/BaseFrameFactory.cpp
    src/CoordinateMapping.cpp
    src/FramePreparationService.cpp
)

target_include_directories(AlgorithmManagement
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(AlgorithmManagement
    PUBLIC
        AlgorithmConnector
        FrameCore
        Qt6::Widgets
)

target_compile_features(AlgorithmManagement PUBLIC cxx_std_20)

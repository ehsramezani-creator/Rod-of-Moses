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

if(BUILD_TESTING)
    add_executable(AlgorithmRegistryTests
        tests/AlgorithmRegistryTests.cpp
    )
    target_link_libraries(AlgorithmRegistryTests PRIVATE AlgorithmManagement)
    add_test(
        NAME AlgorithmRegistryUnitTests
        COMMAND AlgorithmRegistryTests
    )

    add_executable(AlgorithmManagerTests
        tests/AlgorithmManagerTests.cpp
    )
    target_link_libraries(AlgorithmManagerTests PRIVATE AlgorithmManagement)
    add_test(
        NAME AlgorithmManagerUnitTests
        COMMAND AlgorithmManagerTests
    )

    add_executable(FramePreparationTests
        tests/FramePreparationTests.cpp
    )
    target_link_libraries(FramePreparationTests PRIVATE AlgorithmManagement)
    add_test(
        NAME FramePreparationUnitTests
        COMMAND FramePreparationTests
    )
endif()


# UI shell is intentionally separate from the AlgorithmManager core library.
# It does not instantiate or own an AlgorithmManager instance.
add_library(AlgorithmManagementUi STATIC
    ui/AlgorithmManagementWindow.cpp
)

target_include_directories(AlgorithmManagementUi
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(AlgorithmManagementUi
    PUBLIC
        Qt6::Widgets
)

target_compile_features(AlgorithmManagementUi PUBLIC cxx_std_20)

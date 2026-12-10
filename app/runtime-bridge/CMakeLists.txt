add_library(ApplicationRuntimeBridge STATIC
    src/ApplicationRuntimeBridge.cpp
)

target_include_directories(ApplicationRuntimeBridge
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(ApplicationRuntimeBridge
    PUBLIC
        S01ToS02AcquiredFrameContract
)

target_compile_features(ApplicationRuntimeBridge PUBLIC cxx_std_20)

if(BUILD_TESTING)
    add_executable(ApplicationRuntimeBridgeTests
        tests/ApplicationRuntimeBridgeTests.cpp
    )
    target_link_libraries(ApplicationRuntimeBridgeTests
        PRIVATE ApplicationRuntimeBridge
    )
    target_compile_features(ApplicationRuntimeBridgeTests PRIVATE cxx_std_20)
    add_test(
        NAME ApplicationRuntimeBridgeUnitTests
        COMMAND ApplicationRuntimeBridgeTests
    )
endif()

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

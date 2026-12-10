cmake_minimum_required(VERSION 3.25)

project(S01ToS02AcquiredFrameContract VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(OpenCV 4 REQUIRED COMPONENTS core)

add_library(S01ToS02AcquiredFrameContract STATIC
    src/AcquiredFrameV1.cpp
)

target_include_directories(S01ToS02AcquiredFrameContract
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(S01ToS02AcquiredFrameContract
    PUBLIC
        ${OpenCV_LIBS}
)

target_compile_features(S01ToS02AcquiredFrameContract PUBLIC cxx_std_20)

include(CTest)
if(BUILD_TESTING)
    add_executable(S01ToS02AcquiredFrameContractTests
        tests/AcquiredFrameContractTests.cpp
    )
    target_link_libraries(S01ToS02AcquiredFrameContractTests
        PRIVATE S01ToS02AcquiredFrameContract
    )
    add_test(
        NAME S01ToS02AcquiredFrameContractUnitTests
        COMMAND S01ToS02AcquiredFrameContractTests
    )
endif()

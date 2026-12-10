find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc imgcodecs)

add_library(TemplateMatching STATIC
    include/TemplateMatching/TemplateMatchingOutputV2.h
    include/TemplateMatching/TemplateMatchingModule.h
    src/TemplateMatchingConnector.cpp
    src/TemplateMatchingModule.cpp
)
target_include_directories(TemplateMatching PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${OpenCV_INCLUDE_DIRS}
)
target_link_libraries(TemplateMatching PUBLIC
    AlgorithmConnector
    AlgorithmManagement
    ${OpenCV_LIBS}
)
target_compile_features(TemplateMatching PUBLIC cxx_std_20)

if(BUILD_TESTING)
    add_executable(TemplateMatchingConnectorTests tests/TemplateMatchingConnectorTests.cpp)
    target_link_libraries(TemplateMatchingConnectorTests PRIVATE TemplateMatching)
    add_test(NAME TemplateMatchingConnectorUnitTests COMMAND TemplateMatchingConnectorTests)
endif()

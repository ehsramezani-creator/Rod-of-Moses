foreach(required_var APP_DIR PACKAGE_DIR QT_PLUGIN_SOURCE)
    if(NOT DEFINED ${required_var} OR "${${required_var}}" STREQUAL "")
        message(FATAL_ERROR "Missing required variable: ${required_var}")
    endif()
endforeach()

set(APP_SOURCE "${APP_DIR}/InputSourceApp.exe")

if(NOT EXISTS "${APP_SOURCE}")
    message(FATAL_ERROR "Application executable not found: ${APP_SOURCE}")
endif()

if(NOT EXISTS "${QT_PLUGIN_SOURCE}")
    message(FATAL_ERROR "Qt platform plugin not found: ${QT_PLUGIN_SOURCE}")
endif()

file(GLOB RUNTIME_DLLS LIST_DIRECTORIES FALSE "${APP_DIR}/*.dll")

if(NOT RUNTIME_DLLS)
    message(FATAL_ERROR "No runtime DLLs found in: ${APP_DIR}")
endif()

file(MAKE_DIRECTORY "${PACKAGE_DIR}")
file(MAKE_DIRECTORY "${PACKAGE_DIR}/platforms")

set(COPIED_DLL_NAMES)

foreach(DLL_PATH IN LISTS RUNTIME_DLLS)
    get_filename_component(DLL_NAME "${DLL_PATH}" NAME)
    list(APPEND COPIED_DLL_NAMES "${DLL_NAME}")
    file(COPY_FILE
        "${DLL_PATH}"
        "${PACKAGE_DIR}/${DLL_NAME}"
        ONLY_IF_DIFFERENT
    )
endforeach()

# Remove obsolete root-level DLLs left by previous deployments.
file(GLOB EXISTING_PACKAGE_DLLS
    LIST_DIRECTORIES FALSE
    "${PACKAGE_DIR}/*.dll"
)

foreach(OLD_DLL IN LISTS EXISTING_PACKAGE_DLLS)
    get_filename_component(OLD_DLL_NAME "${OLD_DLL}" NAME)
    if(NOT OLD_DLL_NAME IN_LIST COPIED_DLL_NAMES)
        file(REMOVE "${OLD_DLL}")
    endif()
endforeach()

file(COPY_FILE
    "${APP_SOURCE}"
    "${PACKAGE_DIR}/InputSourceApp.exe"
    ONLY_IF_DIFFERENT
)

file(COPY_FILE
    "${QT_PLUGIN_SOURCE}"
    "${PACKAGE_DIR}/platforms/qwindows.dll"
    ONLY_IF_DIFFERENT
)

file(WRITE "${PACKAGE_DIR}/qt.conf"
    "[Paths]\nPrefix = .\nPlugins = platforms\n"
)

message(STATUS "InputSourceApp deployed to: ${PACKAGE_DIR}")
message(STATUS "Runtime DLL count: ${COPIED_DLL_NAMES}")

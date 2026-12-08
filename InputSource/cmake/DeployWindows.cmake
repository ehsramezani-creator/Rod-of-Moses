foreach(required_var APP_DIR WORKER_SOURCE PACKAGE_DIR CONFIG QT_PLUGIN_DIR QT_DLL_DIR)
    if(NOT DEFINED ${required_var} OR "${${required_var}}" STREQUAL "")
        message(FATAL_ERROR "Missing required variable: ${required_var}")
    endif()
endforeach()

if(NOT IS_DIRECTORY "${QT_DLL_DIR}")
    message(FATAL_ERROR "Qt DLL directory not found: ${QT_DLL_DIR}")
endif()

set(APP_SOURCE "${APP_DIR}/InputSourceApp.exe")

if(NOT EXISTS "${APP_SOURCE}")
    message(FATAL_ERROR "Application not found: ${APP_SOURCE}")
endif()

if(NOT EXISTS "${WORKER_SOURCE}")
    message(FATAL_ERROR "Required capture worker not found: ${WORKER_SOURCE}")
endif()

get_filename_component(WORKER_NAME "${WORKER_SOURCE}" NAME)
if(NOT WORKER_NAME STREQUAL "InputSourceWorker.exe")
    message(FATAL_ERROR "Unexpected capture worker executable name: ${WORKER_NAME}")
endif()

# Select the Qt platform plugin for the active configuration.

if(CONFIG STREQUAL "Debug")
    set(QT_PLUGIN_NAME "qwindowsd.dll")
    set(QT_RUNTIME_SUFFIX "d")
else()
    set(QT_PLUGIN_NAME "qwindows.dll")
    set(QT_RUNTIME_SUFFIX "")
endif()

set(QT_PLUGIN_SOURCE "${QT_PLUGIN_DIR}/platforms/${QT_PLUGIN_NAME}")

if(NOT EXISTS "${QT_PLUGIN_SOURCE}")
    message(FATAL_ERROR "Qt plugin not found: ${QT_PLUGIN_SOURCE}")
endif()

# Start with a clean package directory.

if(EXISTS "${PACKAGE_DIR}")
    file(REMOVE_RECURSE "${PACKAGE_DIR}")
endif()

file(MAKE_DIRECTORY "${PACKAGE_DIR}")
file(MAKE_DIRECTORY "${PACKAGE_DIR}/platforms")

# Copy the application and its required process-isolated capture worker.

file(COPY_FILE
    "${APP_SOURCE}"
    "${PACKAGE_DIR}/InputSourceApp.exe"
)

file(COPY_FILE
    "${WORKER_SOURCE}"
    "${PACKAGE_DIR}/InputSourceWorker.exe"
)

# Copy the Qt platform plugin.

file(COPY_FILE
    "${QT_PLUGIN_SOURCE}"
    "${PACKAGE_DIR}/platforms/${QT_PLUGIN_NAME}"
)

# Use normalized paths when processing runtime dependencies.

if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()

# Scan dependencies of both executables and the Qt platform plugin. The worker
# may acquire additional backend DLLs as source adapters are introduced.

get_filename_component(WORKER_DIR "${WORKER_SOURCE}" DIRECTORY)

file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${APP_SOURCE}" "${WORKER_SOURCE}"
    MODULES "${QT_PLUGIN_SOURCE}"
    DIRECTORIES "${QT_DLL_DIR}" "${APP_DIR}" "${WORKER_DIR}"

    PRE_EXCLUDE_REGEXES
        "^api-ms-.*"
        "^ext-ms-.*"

    POST_EXCLUDE_REGEXES
        "^[A-Za-z]:/[Ww][Ii][Nn][Dd][Oo][Ww][Ss]/.*"

    RESOLVED_DEPENDENCIES_VAR RESOLVED_DLLS
    UNRESOLVED_DEPENDENCIES_VAR UNRESOLVED_DLLS
    CONFLICTING_DEPENDENCIES_PREFIX CONFLICTS
)

set(COPIED_DLLS "")
set(SKIPPED_SYSTEM_DLLS "")

# Copy resolved runtime dependencies.

foreach(DLL IN LISTS RESOLVED_DLLS)

    file(TO_CMAKE_PATH "${DLL}" DLL_NORMALIZED)
    string(TOLOWER "${DLL_NORMALIZED}" DLL_LOWER)

    # Exclude Windows system directories.

    if(DLL_LOWER MATCHES "^[a-z]:/windows/"
       OR DLL_LOWER MATCHES "^/windows/"
       OR DLL_LOWER MATCHES "/windows/system32/"
       OR DLL_LOWER MATCHES "/windows/syswow64/"
       OR DLL_LOWER MATCHES "/windows/winsxs/"
       OR DLL_LOWER MATCHES "/windows/servicing/")

        list(APPEND SKIPPED_SYSTEM_DLLS "${DLL}")
        continue()
    endif()

    # Exclude Windows API-set contract DLLs.

    get_filename_component(DLL_NAME "${DLL}" NAME)
    string(TOLOWER "${DLL_NAME}" DLL_NAME_LOWER)

    if(DLL_NAME_LOWER MATCHES "^(api-ms-|ext-ms-)")

        list(APPEND SKIPPED_SYSTEM_DLLS "${DLL}")
        continue()
    endif()

    # Copy application runtime dependencies.

    file(COPY_FILE
        "${DLL}"
        "${PACKAGE_DIR}/${DLL_NAME}"
        ONLY_IF_DIFFERENT
    )

    list(APPEND COPIED_DLLS "${DLL_NAME}")

endforeach()

# Explicitly copy Qt Core and Gui runtime libraries.

foreach(QT_MODULE Core Gui)

    set(QT_DLL_NAME "Qt6${QT_MODULE}${QT_RUNTIME_SUFFIX}.dll")
    set(QT_DLL_SOURCE "${QT_DLL_DIR}/${QT_DLL_NAME}")

    if(NOT EXISTS "${QT_DLL_SOURCE}")
        message(FATAL_ERROR "Required Qt DLL not found: ${QT_DLL_SOURCE}")
    endif()

    file(COPY_FILE
        "${QT_DLL_SOURCE}"
        "${PACKAGE_DIR}/${QT_DLL_NAME}"
        ONLY_IF_DIFFERENT
    )

    list(FIND COPIED_DLLS "${QT_DLL_NAME}" QT_DLL_INDEX)

    if(QT_DLL_INDEX EQUAL -1)
        list(APPEND COPIED_DLLS "${QT_DLL_NAME}")
    endif()

endforeach()

# Deploy the official x64 MSVC Release runtime DLLs.
if(NOT CONFIG STREQUAL "Debug")
    # Prefer the environment value when the build was launched from a Visual
    # Studio developer environment. GitHub Actions may invoke MSBuild without
    # that environment, so fall back to the exact Visual Studio instance and
    # platform toolset selected by CMake.
    set(MSVC_CRT_DIRS "")
    set(MSVC_REDIST_DISCOVERY "")

    if(NOT "$ENV{VCToolsRedistDir}" STREQUAL "")
        file(GLOB MSVC_CRT_DIRS
            LIST_DIRECTORIES true
            "$ENV{VCToolsRedistDir}/x64/Microsoft.VC*.CRT"
        )
        if(MSVC_CRT_DIRS)
            set(MSVC_REDIST_DISCOVERY "VCToolsRedistDir")
        endif()
    endif()

    if(NOT MSVC_CRT_DIRS)
        if(NOT DEFINED VS_INSTALLATION_DIR OR
           "${VS_INSTALLATION_DIR}" STREQUAL "" OR
           NOT IS_DIRECTORY "${VS_INSTALLATION_DIR}")
            message(FATAL_ERROR
                "MSVC Redistributable discovery failed: VCToolsRedistDir is unset or invalid, "
                "and the selected Visual Studio installation directory was not provided or does not exist. "
                "VS_INSTALLATION_DIR='${VS_INSTALLATION_DIR}'."
            )
        endif()

        if(NOT DEFINED VS_PLATFORM_TOOLSET OR
           NOT "${VS_PLATFORM_TOOLSET}" MATCHES "^v([0-9]+)$")
            message(FATAL_ERROR
                "MSVC Redistributable discovery failed: unsupported or missing Visual Studio platform toolset "
                "'${VS_PLATFORM_TOOLSET}'. Expected a value such as v143."
            )
        endif()

        set(MSVC_TOOLSET_NUMBER "${CMAKE_MATCH_1}")
        file(GLOB MSVC_CRT_DIRS
            LIST_DIRECTORIES true
            "${VS_INSTALLATION_DIR}/VC/Redist/MSVC/*/x64/Microsoft.VC${MSVC_TOOLSET_NUMBER}.CRT"
        )
        set(MSVC_REDIST_DISCOVERY "selected Visual Studio instance '${VS_INSTALLATION_DIR}' and toolset '${VS_PLATFORM_TOOLSET}'")
    endif()

    list(LENGTH MSVC_CRT_DIRS MSVC_CRT_DIR_COUNT)
    if(NOT MSVC_CRT_DIR_COUNT EQUAL 1)
        message(FATAL_ERROR
            "Expected exactly one x64 MSVC CRT directory from ${MSVC_REDIST_DISCOVERY}; "
            "found ${MSVC_CRT_DIR_COUNT}: ${MSVC_CRT_DIRS}"
        )
    endif()

    list(GET MSVC_CRT_DIRS 0 MSVC_CRT_DIR)
    message(STATUS "MSVC Release CRT source (${MSVC_REDIST_DISCOVERY}): ${MSVC_CRT_DIR}")

    foreach(MSVC_DLL
        msvcp140.dll
        msvcp140_1.dll
        msvcp140_2.dll
        msvcp140_atomic_wait.dll
        msvcp140_codecvt_ids.dll
        vcruntime140.dll
        vcruntime140_1.dll
    )
        set(MSVC_DLL_SOURCE "${MSVC_CRT_DIR}/${MSVC_DLL}")

        if(NOT EXISTS "${MSVC_DLL_SOURCE}")
            message(FATAL_ERROR "Required MSVC Release runtime DLL not found: ${MSVC_DLL_SOURCE}")
        endif()

        file(COPY_FILE
            "${MSVC_DLL_SOURCE}"
            "${PACKAGE_DIR}/${MSVC_DLL}"
            ONLY_IF_DIFFERENT
        )

        list(APPEND COPIED_DLLS "${MSVC_DLL}")
    endforeach()
endif()
# Also copy DLLs already deployed beside the executable.
# Some Qt dependencies are loaded dynamically and may not be reported by
# GET_RUNTIME_DEPENDENCIES when scanning only the executable and platform plugin.
file(GLOB APP_LOCAL_DLLS
    "${APP_DIR}/*.dll"
)

foreach(DLL IN LISTS APP_LOCAL_DLLS)
    get_filename_component(DLL_NAME "${DLL}" NAME)

    file(COPY_FILE
        "${DLL}"
        "${PACKAGE_DIR}/${DLL_NAME}"
        ONLY_IF_DIFFERENT
    )

    if(NOT DLL_NAME IN_LIST COPIED_DLLS)
        list(APPEND COPIED_DLLS "${DLL_NAME}")
    endif()
endforeach()

# Configure Qt to load plugins from the package directory.

file(WRITE "${PACKAGE_DIR}/qt.conf"
    "[Paths]\nPrefix = .\nPlugins = platforms\n"
)

# Report unresolved dependencies.

if(UNRESOLVED_DLLS)
    message(WARNING
        "Unresolved runtime dependencies: ${UNRESOLVED_DLLS}"
    )
endif()

message(STATUS "Standalone package: ${PACKAGE_DIR}")
message(STATUS "Configuration: ${CONFIG}")
message(STATUS "Qt DLL directory: ${QT_DLL_DIR}")
message(STATUS "Qt plugin: ${QT_PLUGIN_NAME}")
message(STATUS "Copied runtime DLLs: ${COPIED_DLLS}")
message(STATUS "Skipped Windows DLLs: ${SKIPPED_SYSTEM_DLLS}")
# Ili2dbDependencies.cmake — controlled dependency resolution.
#
# Required targets: ilic::core, iox::ilic (06-implementation-phases.md §Phase 0).
#
# Resolution order:
#   1. ILI2DB_USE_SYSTEM_PACKAGES=ON  -> find_package(ilic/iox CONFIG REQUIRED).
#      Note: iox-cpp currently publishes no install rules, so an iox CMake
#      package only exists if the consumer installs one itself. Therefore
#      this mode is opt-in and the source-based fallback is the default.
#   2. ILIC_SOURCE_DIR / IOX_SOURCE_DIR  -> add_subdirectory (read-only use).
#   3. FetchContent at the pinned baselines (Ili2dbBaseline.cmake).
#
# ilic is provisioned *through* iox (IOX_ILIC_SOURCE_DIR / IOX_FETCH_ILIC +
# IOX_ILIC_GIT_TAG): iox-cpp adds ilic as a subdirectory itself, so adding it
# a second time here would fail with a duplicate source directory error.
#
# Options set before iox is added:
#   IOX_ENABLE_ILIC=ON    iox::ilic target
#   IOX_BUILD_EXAMPLES=OFF, IOX_BUILD_TOOLS=OFF
#   BUILD_TESTING=OFF     iox registers its whole test tree when BUILD_TESTING
#                         is ON, even as an embedded subdirectory. Restored
#                         afterwards; this never affects our own tests.
#   ILIC_BUILD_CLI/TESTS=OFF, ILIC_ENABLE_NATIVE_REPOSITORY=OFF
#                         (set by iox-cpp when it provisions ilic)

include_guard(GLOBAL)

include(FetchContent)

option(ILI2DB_USE_SYSTEM_PACKAGES
    "Resolve ilic/iox via find_package(CONFIG REQUIRED) instead of the source-based fallback"
    OFF
)

set(ILI2DB_DEP_RESOLUTION_MODE "")

# Extract "VERSION x.y.z" from a dependency's top-level CMakeLists.txt.
function(ili2db_extract_project_version cmake_file out_version)
    set(${out_version} "unknown" PARENT_SCOPE)
    if(NOT EXISTS "${cmake_file}")
        return()
    endif()
    file(READ "${cmake_file}" _ili2db_file_content)
    string(REGEX MATCH
        "project\\([^\n]*VERSION[ \t]+([0-9]+\\.[0-9]+(\\.[0-9]+)?)"
        _ili2db_version_match "${_ili2db_file_content}")
    if(CMAKE_MATCH_1)
        set(${out_version} "${CMAKE_MATCH_1}" PARENT_SCOPE)
    endif()
endfunction()

# Resolve a short commit sha of a dependency source checkout, if possible.
function(ili2db_detect_commit source_dir out_commit)
    set(${out_commit} "" PARENT_SCOPE)
    if(source_dir STREQUAL "" OR NOT EXISTS "${source_dir}/.git")
        return()
    endif()
    find_package(Git QUIET)
    if(NOT Git_FOUND)
        return()
    endif()
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${source_dir}" rev-parse --short=12 HEAD
        RESULT_VARIABLE _ili2db_git_result
        OUTPUT_VARIABLE _ili2db_git_output
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(_ili2db_git_result EQUAL 0 AND NOT _ili2db_git_output STREQUAL "")
        set(${out_commit} "${_ili2db_git_output}" PARENT_SCOPE)
    endif()
endfunction()

function(ili2db_resolve_dependencies)
    set(ILI2DB_ILIC_VERSION "unknown")
    set(ILI2DB_IOX_VERSION "unknown")
    set(ILI2DB_ILIC_COMMIT "")
    set(ILI2DB_IOX_COMMIT "")
    set(_ili2db_ilic_src_dir "")

    if(ILI2DB_USE_SYSTEM_PACKAGES)
        find_package(ilic CONFIG REQUIRED)
        find_package(iox CONFIG REQUIRED)
        if(NOT TARGET ilic::core OR NOT TARGET iox::ilic)
            message(FATAL_ERROR
                "ILI2DB_USE_SYSTEM_PACKAGES requires targets ilic::core and "
                "iox::ilic from the found CMake packages")
        endif()
        set(ILI2DB_DEP_RESOLUTION_MODE "find_package")
        set(ILI2DB_ILIC_VERSION "${ilic_VERSION}")
        set(ILI2DB_IOX_VERSION "${iox_VERSION}")
    else()
        # Source-based resolution; BUILD_TESTING is saved and restored so that
        # only ili2db-cpp registers tests.
        set(_ili2db_saved_build_testing "${BUILD_TESTING}")
        set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

        set(IOX_ENABLE_ILIC ON CACHE BOOL "" FORCE)
        set(IOX_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(IOX_BUILD_TOOLS OFF CACHE BOOL "" FORCE)

        if(NOT ILIC_SOURCE_DIR STREQUAL "")
            if(NOT EXISTS "${ILIC_SOURCE_DIR}/CMakeLists.txt")
                message(FATAL_ERROR
                    "ILIC_SOURCE_DIR does not contain ilic-fork: ${ILIC_SOURCE_DIR}")
            endif()
            set(IOX_ILIC_SOURCE_DIR "${ILIC_SOURCE_DIR}" CACHE PATH "" FORCE)
        else()
            set(IOX_FETCH_ILIC ON CACHE BOOL "" FORCE)
            set(IOX_ILIC_GIT_TAG "${ILI2DB_ILIC_GIT_TAG}" CACHE STRING "" FORCE)
        endif()

        if(NOT IOX_SOURCE_DIR STREQUAL "")
            if(NOT EXISTS "${IOX_SOURCE_DIR}/CMakeLists.txt")
                message(FATAL_ERROR
                    "IOX_SOURCE_DIR does not contain iox-cpp: ${IOX_SOURCE_DIR}")
            endif()
            add_subdirectory("${IOX_SOURCE_DIR}"
                "${CMAKE_BINARY_DIR}/deps/iox"
                EXCLUDE_FROM_ALL)
            set(ILI2DB_DEP_RESOLUTION_MODE "source-dir")
        else()
            FetchContent_Declare(iox
                GIT_REPOSITORY "${ILI2DB_IOX_GIT_REPOSITORY}"
                GIT_TAG "${ILI2DB_IOX_GIT_TAG}"
            )
            FetchContent_MakeAvailable(iox)
            set(ILI2DB_DEP_RESOLUTION_MODE "fetchcontent")
        endif()

        set(BUILD_TESTING "${_ili2db_saved_build_testing}" CACHE BOOL "" FORCE)

        if(NOT TARGET ilic::core)
            message(FATAL_ERROR
                "iox-cpp did not provide the required target ilic::core "
                "(expected at pinned baseline ${ILI2DB_ILIC_BASELINE_COMMIT})")
        endif()
        if(NOT TARGET iox::ilic)
            message(FATAL_ERROR
                "iox-cpp at ${ILI2DB_IOX_BASELINE_COMMIT} does not provide the "
                "required target iox::ilic (IOX_ENABLE_ILIC=ON)")
        endif()

        # Determine the actually used dependency source directories for
        # version/commit detection. When dependencies are fetched,
        # FetchContent populates them below ${CMAKE_BINARY_DIR}/_deps; the
        # <name>_SOURCE_DIR variable is only set inside iox's directory scope
        # for ilic and is therefore not visible here.
        if(NOT ILIC_SOURCE_DIR STREQUAL "")
            set(_ili2db_ilic_src_dir "${ILIC_SOURCE_DIR}")
        elseif(EXISTS "${CMAKE_BINARY_DIR}/_deps/ilic-src/CMakeLists.txt")
            set(_ili2db_ilic_src_dir "${CMAKE_BINARY_DIR}/_deps/ilic-src")
        else()
            set(_ili2db_ilic_src_dir "")
        endif()

        if(NOT IOX_SOURCE_DIR STREQUAL "")
            set(_ili2db_iox_src_dir "${IOX_SOURCE_DIR}")
        elseif(EXISTS "${CMAKE_BINARY_DIR}/_deps/iox-src/CMakeLists.txt")
            set(_ili2db_iox_src_dir "${CMAKE_BINARY_DIR}/_deps/iox-src")
        else()
            set(_ili2db_iox_src_dir "")
        endif()

        ili2db_extract_project_version("${_ili2db_ilic_src_dir}/CMakeLists.txt"
            ILI2DB_ILIC_VERSION)
        ili2db_extract_project_version("${_ili2db_iox_src_dir}/CMakeLists.txt"
            ILI2DB_IOX_VERSION)
        ili2db_detect_commit("${_ili2db_ilic_src_dir}" ILI2DB_ILIC_COMMIT)
        ili2db_detect_commit("${_ili2db_iox_src_dir}" ILI2DB_IOX_COMMIT)
    endif()

    message(STATUS
        "ili2db-cpp dependencies: ilic-fork ${ILI2DB_ILIC_VERSION} "
        "(${ILI2DB_ILIC_COMMIT}), iox-cpp ${ILI2DB_IOX_VERSION} "
        "(${ILI2DB_IOX_COMMIT}) via ${ILI2DB_DEP_RESOLUTION_MODE}")

    set(ILI2DB_DEP_RESOLUTION_MODE "${ILI2DB_DEP_RESOLUTION_MODE}" PARENT_SCOPE)
    set(ILI2DB_ILIC_VERSION "${ILI2DB_ILIC_VERSION}" PARENT_SCOPE)
    set(ILI2DB_IOX_VERSION "${ILI2DB_IOX_VERSION}" PARENT_SCOPE)
    set(ILI2DB_ILIC_COMMIT "${ILI2DB_ILIC_COMMIT}" PARENT_SCOPE)
    set(ILI2DB_IOX_COMMIT "${ILI2DB_IOX_COMMIT}" PARENT_SCOPE)
    set(ILI2DB_ILIC_SOURCE_DIR "${_ili2db_ilic_src_dir}" PARENT_SCOPE)
endfunction()

# Architecture guard: the mapping module must never depend on database or
# transfer infrastructure (02-architecture.md §3.2, 06-implementation-phases.md
# phase 0 exit criteria). Enforced at configure time; a violation blocks the
# build. Additionally records a marker file consumed by the ctest
# architecture check for CI visibility.
function(ili2db_check_module_dependencies)
    set(_ili2db_marker "${PROJECT_BINARY_DIR}/module-dependency-check.txt")

    set(_ili2db_violations "")

    get_target_property(_ili2db_mapping_links ili2db-mapping INTERFACE_LINK_LIBRARIES)
    if(_ili2db_mapping_links AND
       NOT _ili2db_mapping_links STREQUAL "INTERFACE_LINK_LIBRARIES-NOTFOUND")
        foreach(_ili2db_link ${_ili2db_mapping_links})
            if(_ili2db_link MATCHES "pq|sqlite|postgres|gpkg|iox|xtf")
                list(APPEND _ili2db_violations
                    "ili2db-mapping links ${_ili2db_link} (forbidden: db/transfer)")
            endif()
        endforeach()
    endif()

    get_target_property(_ili2db_model_links ili2db-model INTERFACE_LINK_LIBRARIES)
    if(_ili2db_model_links AND
       NOT _ili2db_model_links STREQUAL "INTERFACE_LINK_LIBRARIES-NOTFOUND")
        foreach(_ili2db_link ${_ili2db_model_links})
            if(_ili2db_link MATCHES "pq|sqlite|postgres|gpkg|xtf")
                list(APPEND _ili2db_violations
                    "ili2db-model links ${_ili2db_link} (forbidden: db/transfer)")
            endif()
        endforeach()
        if(NOT "ili2db::core" IN_LIST _ili2db_model_links)
            list(APPEND _ili2db_violations
                "ili2db-model must link ili2db::core")
        endif()
    else()
        list(APPEND _ili2db_violations "ili2db-model has no link interface")
    endif()

    # Phase 5 module rules (02-architecture.md §3.1/§3.2):
    # schema -> core/mapping only; db -> core only; metadata must not link
    # drivers; postgres is the only libpq consumer and must not link gpkg.
    set(_ili2db_db_free_modules ili2db-schema ili2db-db ili2db-metadata)
    foreach(_ili2db_module ${_ili2db_db_free_modules})
        get_target_property(_ili2db_links ${_ili2db_module} INTERFACE_LINK_LIBRARIES)
        if(_ili2db_links AND
           NOT _ili2db_links STREQUAL "INTERFACE_LINK_LIBRARIES-NOTFOUND")
            foreach(_ili2db_link ${_ili2db_links})
                if(_ili2db_link MATCHES "pq|sqlite|postgres|gpkg|iox|xtf")
                    list(APPEND _ili2db_violations
                        "${_ili2db_module} links ${_ili2db_link} (forbidden: db/transfer)")
                endif()
            endforeach()
        endif()
    endforeach()
    get_target_property(_ili2db_schema_links ili2db-schema INTERFACE_LINK_LIBRARIES)
    if(_ili2db_schema_links AND
       NOT _ili2db_schema_links STREQUAL "INTERFACE_LINK_LIBRARIES-NOTFOUND")
        if(NOT "ili2db::mapping" IN_LIST _ili2db_schema_links)
            list(APPEND _ili2db_violations
                "ili2db-schema must link ili2db::mapping")
        endif()
        foreach(_ili2db_link ${_ili2db_schema_links})
            if(_ili2db_link MATCHES "ilic|metamodel")
                list(APPEND _ili2db_violations
                    "ili2db-schema links ${_ili2db_link} (forbidden: metamodel)")
            endif()
        endforeach()
    endif()
    get_target_property(_ili2db_db_links ili2db-db INTERFACE_LINK_LIBRARIES)
    if(_ili2db_db_links AND
       NOT _ili2db_db_links STREQUAL "INTERFACE_LINK_LIBRARIES-NOTFOUND")
        foreach(_ili2db_link ${_ili2db_db_links})
            if(_ili2db_link MATCHES "mapping|model|schema")
                list(APPEND _ili2db_violations
                    "ili2db-db links ${_ili2db_link} (forbidden: mapping/model/schema)")
            endif()
        endforeach()
    endif()
    if(TARGET ili2db-postgres)
        get_target_property(_ili2db_pg_links ili2db-postgres INTERFACE_LINK_LIBRARIES)
        if(_ili2db_pg_links AND
           NOT _ili2db_pg_links STREQUAL "INTERFACE_LINK_LIBRARIES-NOTFOUND")
            foreach(_ili2db_link ${_ili2db_pg_links})
                if(_ili2db_link MATCHES "gpkg|sqlite")
                    list(APPEND _ili2db_violations
                        "ili2db-postgres links ${_ili2db_link} (forbidden: gpkg)")
                endif()
            endforeach()
        endif()
    endif()
    if(TARGET ili2db-gpkg)
        get_target_property(_ili2db_gpkg_links ili2db-gpkg INTERFACE_LINK_LIBRARIES)
        if(_ili2db_gpkg_links AND
           NOT _ili2db_gpkg_links STREQUAL "INTERFACE_LINK_LIBRARIES-NOTFOUND")
            foreach(_ili2db_link ${_ili2db_gpkg_links})
                if(_ili2db_link MATCHES "pq|postgres")
                    list(APPEND _ili2db_violations
                        "ili2db-gpkg links ${_ili2db_link} (forbidden: postgres)")
                endif()
            endforeach()
        endif()
    endif()
    if(TARGET ili2db-transfer)
        get_target_property(_ili2db_tf_links ili2db-transfer INTERFACE_LINK_LIBRARIES)
        if(_ili2db_tf_links AND
           NOT _ili2db_tf_links STREQUAL "INTERFACE_LINK_LIBRARIES-NOTFOUND")
            foreach(_ili2db_link ${_ili2db_tf_links})
                if(_ili2db_link MATCHES "pq|sqlite|postgres|gpkg|ilic::|metamodel")
                    list(APPEND _ili2db_violations
                        "ili2db-transfer links ${_ili2db_link} (forbidden: backend/metamodel)")
                endif()
            endforeach()
        endif()
    endif()

    # Cycle check over the ili2db target graph (depth-limited walk).
    set(_ili2db_visited "")
    set(_ili2db_frontier "ili2db-core;ili2db-model;ili2db-mapping;ili2db-cli-common;ili2db-schema;ili2db-db;ili2db-metadata")
    if(TARGET ili2db-postgres)
        list(APPEND _ili2db_frontier "ili2db-postgres")
    endif()
    if(TARGET ili2db-transfer)
        list(APPEND _ili2db_frontier "ili2db-transfer")
    endif()
    set(_ili2db_depth 0)
    while(_ili2db_frontier)
        if(_ili2db_depth GREATER 16)
            list(APPEND _ili2db_violations "target graph too deep (suspected cycle)")
            break()
        endif()
        set(_ili2db_next "")
        foreach(_ili2db_t ${_ili2db_frontier})
            if(_ili2db_t IN_LIST _ili2db_visited)
                continue()
            endif()
            list(APPEND _ili2db_visited "${_ili2db_t}")
            if(TARGET ${_ili2db_t})
                get_target_property(_ili2db_links ${_ili2db_t} INTERFACE_LINK_LIBRARIES)
                if(_ili2db_links AND
                   NOT _ili2db_links STREQUAL "INTERFACE_LINK_LIBRARIES-NOTFOUND")
                    foreach(_ili2db_link ${_ili2db_links})
                        if(_ili2db_link MATCHES "^ili2db")
                            list(APPEND _ili2db_next "${_ili2db_link}")
                        endif()
                    endforeach()
                endif()
            endif()
        endforeach()
        list(REMOVE_DUPLICATES _ili2db_next)
        set(_ili2db_frontier "${_ili2db_next}")
        math(EXPR _ili2db_depth "${_ili2db_depth} + 1")
    endwhile()

    if(_ili2db_violations)
        file(WRITE "${_ili2db_marker}" "FAIL\n")
        foreach(_ili2db_v ${_ili2db_violations})
            file(APPEND "${_ili2db_marker}" "${_ili2db_v}\n")
            message(FATAL_ERROR "Module dependency rule violation: ${_ili2db_v}")
        endforeach()
    else()
        file(WRITE "${_ili2db_marker}" "PASS\n")
    endif()
endfunction()

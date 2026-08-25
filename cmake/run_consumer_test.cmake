# run_consumer_test.cmake — installed-package consumer test.
#
# 1. Installs ili2db-cpp from the current build tree into a fresh prefix.
# 2. Verifies the installed package metadata (no source directory leaks).
# 3. Configures, builds and runs the separate consumer project from
#    test/consumer against the installed package.
#
# Pattern follows ilic-fork's cmake/run_installed_package_test.cmake.

if(NOT DEFINED ILI2DB_BUILD_DIR OR
   NOT DEFINED ILI2DB_CONSUMER_SOURCE_DIR OR
   NOT DEFINED ILI2DB_TEST_ROOT OR
   NOT DEFINED ILI2DB_SOURCE_DIR)
    message(FATAL_ERROR "Installed-package consumer test paths are required")
endif()

set(_ili2db_install_prefix "${ILI2DB_TEST_ROOT}/prefix")
set(_ili2db_consumer_build_dir "${ILI2DB_TEST_ROOT}/consumer-build")
file(REMOVE_RECURSE "${ILI2DB_TEST_ROOT}")
file(MAKE_DIRECTORY "${ILI2DB_TEST_ROOT}")

# --- 1. install -------------------------------------------------------------
set(_ili2db_install_command
    "${CMAKE_COMMAND}" --install "${ILI2DB_BUILD_DIR}"
    --prefix "${_ili2db_install_prefix}"
)
if(NOT ILI2DB_BUILD_CONFIG STREQUAL "")
    list(APPEND _ili2db_install_command --config "${ILI2DB_BUILD_CONFIG}")
endif()
execute_process(
    COMMAND ${_ili2db_install_command}
    RESULT_VARIABLE _ili2db_install_result
    OUTPUT_VARIABLE _ili2db_install_output
    ERROR_VARIABLE _ili2db_install_error
)
if(NOT _ili2db_install_result EQUAL 0)
    message(FATAL_ERROR
        "ili2db install failed:\n${_ili2db_install_output}\n${_ili2db_install_error}")
endif()

# --- 2. package metadata sanity ----------------------------------------------
file(GLOB_RECURSE _ili2db_config_files
    "${_ili2db_install_prefix}/*/cmake/ili2db/ili2dbConfig.cmake")
list(LENGTH _ili2db_config_files _ili2db_config_count)
if(NOT _ili2db_config_count EQUAL 1)
    message(FATAL_ERROR
        "Expected exactly one installed ili2dbConfig.cmake, found ${_ili2db_config_count}")
endif()
list(GET _ili2db_config_files 0 _ili2db_config_file)

file(GLOB_RECURSE _ili2db_targets_files
    "${_ili2db_install_prefix}/*/cmake/ili2db/ili2dbTargets.cmake")
list(LENGTH _ili2db_targets_files _ili2db_targets_count)
if(NOT _ili2db_targets_count EQUAL 1)
    message(FATAL_ERROR
        "Expected exactly one installed ili2dbTargets.cmake, found ${_ili2db_targets_count}")
endif()

# The installed package must not leak build/source directories.
foreach(_ili2db_meta_file ${_ili2db_config_files} ${_ili2db_targets_files})
    file(READ "${_ili2db_meta_file}" _ili2db_meta_content)
    file(TO_CMAKE_PATH "${ILI2DB_SOURCE_DIR}" _ili2db_normalized_source)
    file(TO_CMAKE_PATH "${ILI2DB_BUILD_DIR}" _ili2db_normalized_build)
    string(FIND "${_ili2db_meta_content}" "${_ili2db_normalized_source}" _ili2db_source_pos)
    if(NOT _ili2db_source_pos EQUAL -1)
        message(FATAL_ERROR
            "Installed ${_ili2db_meta_file} leaks the source directory ${_ili2db_normalized_source}")
    endif()
    string(FIND "${_ili2db_meta_content}" "${_ili2db_normalized_build}" _ili2db_build_pos)
    if(NOT _ili2db_build_pos EQUAL -1)
        message(FATAL_ERROR
            "Installed ${_ili2db_meta_file} leaks the build directory ${_ili2db_normalized_build}")
    endif()
endforeach()

# --- 3. configure consumer ----------------------------------------------------
set(_ili2db_configure_command
    "${CMAKE_COMMAND}"
    -S "${ILI2DB_CONSUMER_SOURCE_DIR}"
    -B "${_ili2db_consumer_build_dir}"
    -G "${ILI2DB_GENERATOR}"
    "-DCMAKE_PREFIX_PATH=${_ili2db_install_prefix}"
    "-DILI2DB_CONSUMER_ILIC_GIT_TAG=${ILI2DB_CONSUMER_ILIC_GIT_TAG}"
    "-DILI2DB_CONSUMER_IOX_GIT_TAG=${ILI2DB_CONSUMER_IOX_GIT_TAG}"
)
if(NOT ILI2DB_GENERATOR_PLATFORM STREQUAL "")
    list(APPEND _ili2db_configure_command -A "${ILI2DB_GENERATOR_PLATFORM}")
endif()
if(NOT ILI2DB_GENERATOR_TOOLSET STREQUAL "")
    list(APPEND _ili2db_configure_command -T "${ILI2DB_GENERATOR_TOOLSET}")
endif()
if(NOT ILI2DB_BUILD_CONFIG STREQUAL "")
    list(APPEND _ili2db_configure_command "-DCMAKE_BUILD_TYPE=${ILI2DB_BUILD_CONFIG}")
endif()
if((DEFINED ILI2DB_CONSUMER_ILIC_SOURCE_DIR AND
    NOT ILI2DB_CONSUMER_ILIC_SOURCE_DIR STREQUAL "") OR
   (DEFINED ILI2DB_CONSUMER_IOX_SOURCE_DIR AND
    NOT ILI2DB_CONSUMER_IOX_SOURCE_DIR STREQUAL ""))
    list(APPEND _ili2db_configure_command
        "-DILI2DB_CONSUMER_ILIC_SOURCE_DIR=${ILI2DB_CONSUMER_ILIC_SOURCE_DIR}")
    list(APPEND _ili2db_configure_command
        "-DILI2DB_CONSUMER_IOX_SOURCE_DIR=${ILI2DB_CONSUMER_IOX_SOURCE_DIR}")
endif()
# libpq hints for the consumer's find_dependency(PostgreSQL).
if(DEFINED ENV{ILI2DB_CONSUMER_POSTGRESQL_ROOT} AND
   NOT "$ENV{ILI2DB_CONSUMER_POSTGRESQL_ROOT}" STREQUAL "")
    list(APPEND _ili2db_configure_command
        "-DPostgreSQL_ROOT=$ENV{ILI2DB_CONSUMER_POSTGRESQL_ROOT}")
endif()
if(DEFINED ENV{ILI2DB_CONSUMER_POSTGRESQL_EXECUTABLE} AND
   NOT "$ENV{ILI2DB_CONSUMER_POSTGRESQL_EXECUTABLE}" STREQUAL "")
    list(APPEND _ili2db_configure_command
        "-DPostgreSQL_EXECUTABLE=$ENV{ILI2DB_CONSUMER_POSTGRESQL_EXECUTABLE}")
endif()
if(DEFINED ENV{ILI2DB_CONSUMER_SQLITE3_ROOT} AND
   NOT "$ENV{ILI2DB_CONSUMER_SQLITE3_ROOT}" STREQUAL "")
    list(APPEND _ili2db_configure_command
        "-DSQLite3_ROOT=$ENV{ILI2DB_CONSUMER_SQLITE3_ROOT}")
endif()

execute_process(
    COMMAND ${_ili2db_configure_command}
    RESULT_VARIABLE _ili2db_configure_result
    OUTPUT_VARIABLE _ili2db_configure_output
    ERROR_VARIABLE _ili2db_configure_error
)
if(NOT _ili2db_configure_result EQUAL 0)
    message(FATAL_ERROR
        "Installed-package consumer configure failed:\n"
        "${_ili2db_configure_output}\n${_ili2db_configure_error}")
endif()

# --- 4. build consumer --------------------------------------------------------
set(_ili2db_build_command
    "${CMAKE_COMMAND}" --build "${_ili2db_consumer_build_dir}" --parallel
)
if(NOT ILI2DB_BUILD_CONFIG STREQUAL "")
    list(APPEND _ili2db_build_command --config "${ILI2DB_BUILD_CONFIG}")
endif()
execute_process(
    COMMAND ${_ili2db_build_command}
    RESULT_VARIABLE _ili2db_build_result
    OUTPUT_VARIABLE _ili2db_build_output
    ERROR_VARIABLE _ili2db_build_error
)
if(NOT _ili2db_build_result EQUAL 0)
    message(FATAL_ERROR
        "Installed-package consumer build failed:\n"
        "${_ili2db_build_output}\n${_ili2db_build_error}")
endif()

# --- 5. run consumer ----------------------------------------------------------
set(_ili2db_consumer_exe "${_ili2db_consumer_build_dir}/bin/consumer${ILI2DB_CONSUMER_EXE_SUFFIX}")
execute_process(
    COMMAND "${_ili2db_consumer_exe}"
    RESULT_VARIABLE _ili2db_run_result
    OUTPUT_VARIABLE _ili2db_run_output
    ERROR_VARIABLE _ili2db_run_error
)
if(NOT _ili2db_run_result EQUAL 0)
    message(FATAL_ERROR
        "Installed-package consumer run failed (exit ${_ili2db_run_result}):\n"
        "${_ili2db_run_output}\n${_ili2db_run_error}")
endif()
string(FIND "${_ili2db_run_output}" "consumer ok:" _ili2db_ok_pos)
if(_ili2db_ok_pos EQUAL -1)
    message(FATAL_ERROR
        "Installed-package consumer produced unexpected output:\n${_ili2db_run_output}")
endif()

message(STATUS "Installed-package consumer test passed")

# check_module_dependencies.cmake — ctest companion of the configure-time
# architecture guard ili2db_check_module_dependencies().
#
# The configure-time function blocks the build on any violation and writes a
# marker file; this script makes the result visible as a ctest entry.

if(NOT DEFINED ILI2DB_MARKER_FILE)
    message(FATAL_ERROR "ILI2DB_MARKER_FILE is required")
endif()

if(NOT EXISTS "${ILI2DB_MARKER_FILE}")
    message(FATAL_ERROR
        "module dependency marker missing: ${ILI2DB_MARKER_FILE} "
        "(ili2db_check_module_dependencies did not run)")
endif()

file(READ "${ILI2DB_MARKER_FILE}" _ili2db_marker_content)
string(STRIP "${_ili2db_marker_content}" _ili2db_marker_content)

if(NOT _ili2db_marker_content STREQUAL "PASS")
    message(FATAL_ERROR
        "module dependency check failed:\n${_ili2db_marker_content}")
endif()

message(STATUS "module dependency rules: PASS")

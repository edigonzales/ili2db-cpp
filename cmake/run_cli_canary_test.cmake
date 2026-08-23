# run_cli_canary_test.cmake — smoke test for the native CLI frontends.
#
# Runs the built ili2pg/ili2gpkg/ili2db executables from the host and asserts
# exit codes and key output lines. No Docker involved (12-local-cli-and-
# docker-development.md §2: version/doctor must run without Docker).

if(NOT DEFINED ILI2DB_CLI_ILI2PG OR
   NOT DEFINED ILI2DB_CLI_ILI2GPKG OR
   NOT DEFINED ILI2DB_CLI_ILI2DB OR
   NOT DEFINED ILI2DB_EXPECTED_VERSION)
    message(FATAL_ERROR "run_cli_canary_test.cmake: required -D variables are missing")
endif()

function(run_cli exe)
    execute_process(
        COMMAND "${exe}" ${ARGN}
        RESULT_VARIABLE _ili2db_result
        OUTPUT_VARIABLE _ili2db_stdout
        ERROR_VARIABLE _ili2db_stderr
    )
    set(_ili2db_exit "${_ili2db_result}" PARENT_SCOPE)
    set(_ili2db_stdout "${_ili2db_stdout}" PARENT_SCOPE)
    set(_ili2db_stderr "${_ili2db_stderr}" PARENT_SCOPE)
endfunction()

function(assert_exit expected)
    if(NOT _ili2db_exit EQUAL "${expected}")
        message(FATAL_ERROR
            "expected exit ${expected}, got ${_ili2db_exit}\n"
            "stdout:\n${_ili2db_stdout}\nstderr:\n${_ili2db_stderr}")
    endif()
endfunction()

function(assert_output_contains haystack needle label)
    string(FIND "${haystack}" "${needle}" _ili2db_pos)
    if(_ili2db_pos EQUAL -1)
        message(FATAL_ERROR
            "expected ${label} to contain '${needle}'\n--- ${label} ---\n${haystack}")
    endif()
endfunction()

# --- ili2pg -----------------------------------------------------------------
run_cli("${ILI2DB_CLI_ILI2PG}" version)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "ili2pg ${ILI2DB_EXPECTED_VERSION}" "ili2pg version")
assert_output_contains("${_ili2db_stdout}" "ilic-fork:" "ili2pg version")
assert_output_contains("${_ili2db_stdout}" "iox-cpp:" "ili2pg version")

run_cli("${ILI2DB_CLI_ILI2PG}" --version)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "ili2pg ${ILI2DB_EXPECTED_VERSION}" "ili2pg --version")

run_cli("${ILI2DB_CLI_ILI2PG}" doctor)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "postgres backend:" "ili2pg doctor")

run_cli("${ILI2DB_CLI_ILI2PG}" help)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "Usage: ili2pg" "ili2pg help")
assert_output_contains("${_ili2db_stdout}" "inspect-model" "ili2pg help")

run_cli("${ILI2DB_CLI_ILI2PG}" --help)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "version" "ili2pg --help")

run_cli("${ILI2DB_CLI_ILI2PG}" inspect-model)
assert_exit(2)
assert_output_contains("${_ili2db_stderr}" "requires at least one --model" "ili2pg inspect-model without models")

run_cli("${ILI2DB_CLI_ILI2PG}" no-such-command)
assert_exit(2)
assert_output_contains("${_ili2db_stderr}" "unknown command 'no-such-command'" "ili2pg unknown command")

run_cli("${ILI2DB_CLI_ILI2PG}")
assert_exit(1)
assert_output_contains("${_ili2db_stderr}" "Usage: ili2pg" "ili2pg no args")

# --- ili2gpkg ---------------------------------------------------------------
run_cli("${ILI2DB_CLI_ILI2GPKG}" version)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "ili2gpkg ${ILI2DB_EXPECTED_VERSION}" "ili2gpkg version")

run_cli("${ILI2DB_CLI_ILI2GPKG}" doctor)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "geopackage backend:" "ili2gpkg doctor")

run_cli("${ILI2DB_CLI_ILI2GPKG}" help)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "Usage: ili2gpkg" "ili2gpkg help")

run_cli("${ILI2DB_CLI_ILI2GPKG}" no-such-command)
assert_exit(2)
assert_output_contains("${_ili2db_stderr}" "unknown command 'no-such-command'" "ili2gpkg unknown command")

# --- ili2db (unified developer frontend) ------------------------------------
run_cli("${ILI2DB_CLI_ILI2DB}" version)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "ili2db ${ILI2DB_EXPECTED_VERSION}" "ili2db version")

run_cli("${ILI2DB_CLI_ILI2DB}" doctor)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "postgres backend:" "ili2db doctor")
assert_output_contains("${_ili2db_stdout}" "geopackage backend:" "ili2db doctor")

run_cli("${ILI2DB_CLI_ILI2DB}" help)
assert_exit(0)
assert_output_contains("${_ili2db_stdout}" "Usage: ili2db" "ili2db help")

message(STATUS "CLI canary passed for ili2pg, ili2gpkg and ili2db")

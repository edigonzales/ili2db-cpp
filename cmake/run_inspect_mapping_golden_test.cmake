# run_inspect_mapping_golden_test.cmake — CLI golden test for inspect-mapping.
#
# Runs the local ili2pg binary against every 2xx corpus case and compares
# the canonical JSON byte for byte with the reviewed expected-mapping-*.json
# goldens for both backends. Negative cases (expected-error.txt) must fail
# with exit code 1 and print the recorded error code.

if(NOT DEFINED ILI2DB_CLI_ILI2PG OR
   NOT DEFINED ILI2DB_TEST_CASES_DIR)
    message(FATAL_ERROR
        "run_inspect_mapping_golden_test.cmake: required -D variables missing")
endif()

file(GLOB _ili2db_case_dirs "${ILI2DB_TEST_CASES_DIR}/2*" "${ILI2DB_TEST_CASES_DIR}/3*" "${ILI2DB_TEST_CASES_DIR}/4*")
list(SORT _ili2db_case_dirs)
set(_ili2db_case_count 0)
set(_ili2db_positive_count 0)

foreach(_ili2db_case_dir ${_ili2db_case_dirs})
    if(NOT EXISTS "${_ili2db_case_dir}/model.ili")
        continue()
    endif()
    math(EXPR _ili2db_case_count "${_ili2db_case_count} + 1")

    if(EXISTS "${_ili2db_case_dir}/expected-error.txt")
        execute_process(
            COMMAND "${ILI2DB_CLI_ILI2PG}" inspect-mapping --model
                    "${_ili2db_case_dir}/model.ili"
            RESULT_VARIABLE _ili2db_result
            OUTPUT_VARIABLE _ili2db_stdout
            ERROR_VARIABLE _ili2db_stderr
        )
        if(_ili2db_result EQUAL 0)
            message(FATAL_ERROR
                "negative case ${_ili2db_case_dir} unexpectedly succeeded")
        endif()
        file(READ "${_ili2db_case_dir}/expected-error.txt"
            _ili2db_expected_error)
        string(STRIP "${_ili2db_expected_error}" _ili2db_expected_error)
        string(FIND "${_ili2db_stderr}" "${_ili2db_expected_error}"
            _ili2db_error_pos)
        if(_ili2db_error_pos EQUAL -1)
            message(FATAL_ERROR
                "negative case ${_ili2db_case_dir} did not report "
                "'${_ili2db_expected_error}':\n${_ili2db_stderr}")
        endif()
        continue()
    endif()

    math(EXPR _ili2db_positive_count "${_ili2db_positive_count} + 1")
    foreach(_ili2db_backend postgres gpkg)
        set(_ili2db_golden
            "${_ili2db_case_dir}/expected-mapping-${_ili2db_backend}.json")
        if(NOT EXISTS "${_ili2db_golden}")
            message(FATAL_ERROR
                "missing golden file: ${_ili2db_golden}")
        endif()
        execute_process(
            COMMAND "${ILI2DB_CLI_ILI2PG}" inspect-mapping --model
                    "${_ili2db_case_dir}/model.ili"
                    --backend "${_ili2db_backend}"
            RESULT_VARIABLE _ili2db_result
            OUTPUT_VARIABLE _ili2db_stdout
            ERROR_VARIABLE _ili2db_stderr
        )
        if(NOT _ili2db_result EQUAL 0)
            message(FATAL_ERROR
                "inspect-mapping failed on "
                "${_ili2db_case_dir} (${_ili2db_backend}):\n"
                "${_ili2db_stderr}")
        endif()
        file(READ "${_ili2db_golden}" _ili2db_expected)
        if(NOT _ili2db_stdout STREQUAL _ili2db_expected)
            message(FATAL_ERROR
                "inspect-mapping output differs from golden "
                "${_ili2db_golden}")
        endif()
    endforeach()
endforeach()

if(_ili2db_case_count LESS 42)
    message(FATAL_ERROR
        "expected at least 42 mapping corpus cases, found "
        "${_ili2db_case_count}")
endif()

message(STATUS
    "inspect-mapping CLI golden test passed "
    "(${_ili2db_case_count} cases, ${_ili2db_positive_count} positive)")

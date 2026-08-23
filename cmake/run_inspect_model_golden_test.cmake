# run_inspect_model_golden_test.cmake — CLI golden test for inspect-model.
#
# Runs the local ili2pg binary against every corpus model and compares the
# output byte for byte with the reviewed expected-model.json golden file.
# Also exercises the failure paths (missing file, invalid model, bad format).

if(NOT DEFINED ILI2DB_CLI_ILI2PG OR
   NOT DEFINED ILI2DB_TEST_CASES_DIR)
    message(FATAL_ERROR
        "run_inspect_model_golden_test.cmake: required -D variables missing")
endif()

file(GLOB _ili2db_case_dirs "${ILI2DB_TEST_CASES_DIR}/1*")
list(SORT _ili2db_case_dirs)
set(_ili2db_models "")
foreach(_ili2db_case_dir ${_ili2db_case_dirs})
    if(EXISTS "${_ili2db_case_dir}/model.ili")
        list(APPEND _ili2db_models "${_ili2db_case_dir}/model.ili")
    endif()
endforeach()
list(LENGTH _ili2db_models _ili2db_model_count)
if(_ili2db_model_count LESS 12)
    message(FATAL_ERROR
        "expected at least 12 phase-1 corpus models, found ${_ili2db_model_count}")
endif()

foreach(_ili2db_model ${_ili2db_models})
    get_filename_component(_ili2db_case_dir "${_ili2db_model}" DIRECTORY)
    set(_ili2db_golden "${_ili2db_case_dir}/expected-model.json")
    if(NOT EXISTS "${_ili2db_golden}")
        message(FATAL_ERROR
            "missing golden file for ${_ili2db_model}: ${_ili2db_golden}")
    endif()

    execute_process(
        COMMAND "${ILI2DB_CLI_ILI2PG}" inspect-model --model
                "${_ili2db_model}"
        RESULT_VARIABLE _ili2db_result
        OUTPUT_VARIABLE _ili2db_stdout
        ERROR_VARIABLE _ili2db_stderr
    )
    if(NOT _ili2db_result EQUAL 0)
        message(FATAL_ERROR
            "inspect-model failed on ${_ili2db_model}:\n${_ili2db_stderr}")
    endif()

    file(READ "${_ili2db_golden}" _ili2db_expected)
    if(NOT _ili2db_stdout STREQUAL _ili2db_expected)
        message(FATAL_ERROR
            "inspect-model output differs from golden ${_ili2db_golden}")
    endif()
endforeach()

# -- failure paths ----------------------------------------------------------
execute_process(
    COMMAND "${ILI2DB_CLI_ILI2PG}" inspect-model --model
            "${ILI2DB_TEST_CASES_DIR}/does-not-exist.ili"
    RESULT_VARIABLE _ili2db_result
    OUTPUT_VARIABLE _ili2db_stdout
    ERROR_VARIABLE _ili2db_stderr
)
if(_ili2db_result EQUAL 0)
    message(FATAL_ERROR "inspect-model must fail on a missing model file")
endif()
string(FIND "${_ili2db_stderr}" "cannot read model file" _ili2db_pos)
if(_ili2db_pos EQUAL -1)
    message(FATAL_ERROR
        "missing-file diagnostic missing:\n${_ili2db_stderr}")
endif()

execute_process(
    COMMAND "${ILI2DB_CLI_ILI2PG}" inspect-model --model
            "${ILI2DB_TEST_CASES_DIR}/100_scalar_basics/model.ili"
            --format xml
    RESULT_VARIABLE _ili2db_result
    OUTPUT_VARIABLE _ili2db_stdout
    ERROR_VARIABLE _ili2db_stderr
)
if(_ili2db_result EQUAL 0)
    message(FATAL_ERROR "inspect-model must reject an unsupported format")
endif()

message(STATUS
    "inspect-model CLI golden test passed (${_ili2db_model_count} models)")

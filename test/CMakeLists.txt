# Phase 0 tests: core units, dependency canaries, CLI smoke tests, module
# architecture guard and the installed-package consumer test.
#
# All tests run locally without Docker (AGENTS.md §14a: unit tests of the
# mapping/core must not require Docker; PostgreSQL integration tests start in
# phase 5).

add_executable(ili2db_core_version_test unit/core_version_test.cpp)
target_link_libraries(ili2db_core_version_test PRIVATE ili2db::core)
target_include_directories(ili2db_core_version_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_core_version_test)
add_test(NAME ili2db_core_version COMMAND ili2db_core_version_test)
set_tests_properties(ili2db_core_version PROPERTIES LABELS "unit")

add_executable(ili2db_core_error_test unit/core_error_test.cpp)
target_link_libraries(ili2db_core_error_test PRIVATE ili2db::core)
target_include_directories(ili2db_core_error_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_core_error_test)
add_test(NAME ili2db_core_error COMMAND ili2db_core_error_test)
set_tests_properties(ili2db_core_error PROPERTIES LABELS "unit")

# ilic canary: compiles a tiny ILI model via ModelCompilation. Links
# ili2db::model to also exercise the transitive ilic::core dependency rule.
add_executable(ili2db_ilic_canary_test unit/ilic_canary_test.cpp)
target_link_libraries(ili2db_ilic_canary_test PRIVATE
    ili2db::model iox::ilic)
target_include_directories(ili2db_ilic_canary_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_ilic_canary_test)
add_test(NAME ili2db_ilic_canary COMMAND ili2db_ilic_canary_test)
set_tests_properties(ili2db_ilic_canary PROPERTIES LABELS "canary")

# iox canary: constructs iox::ilic::IlicModelIndex over the compiled store.
add_executable(ili2db_iox_canary_test unit/iox_canary_test.cpp)
target_link_libraries(ili2db_iox_canary_test PRIVATE
    ili2db::model iox::ilic)
target_include_directories(ili2db_iox_canary_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_iox_canary_test)
add_test(NAME ili2db_iox_canary COMMAND ili2db_iox_canary_test)
set_tests_properties(ili2db_iox_canary PROPERTIES LABELS "canary")

# Phase 1: stable IDs, ModelView semantics and the model corpus with golden
# canonical JSON comparison.
add_executable(ili2db_model_ids_test unit/model_ids_test.cpp)
target_link_libraries(ili2db_model_ids_test PRIVATE ili2db::model)
target_include_directories(ili2db_model_ids_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_model_ids_test)
add_test(NAME ili2db_model_ids COMMAND ili2db_model_ids_test)
set_tests_properties(ili2db_model_ids PROPERTIES LABELS "unit")

add_executable(ili2db_model_view_test unit/model_view_test.cpp)
target_link_libraries(ili2db_model_view_test PRIVATE ili2db::model)
target_include_directories(ili2db_model_view_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_model_view_test)
add_test(NAME ili2db_model_view COMMAND ili2db_model_view_test)
set_tests_properties(ili2db_model_view PROPERTIES LABELS "unit")

add_executable(ili2db_model_corpus_test unit/model_corpus_test.cpp)
target_link_libraries(ili2db_model_corpus_test PRIVATE ili2db::model)
target_include_directories(ili2db_model_corpus_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
target_compile_definitions(ili2db_model_corpus_test PRIVATE
    ILI2DB_TEST_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/cases")
ili2db_set_warnings(ili2db_model_corpus_test)
add_test(NAME ili2db_model_corpus COMMAND ili2db_model_corpus_test)
set_tests_properties(ili2db_model_corpus PROPERTIES LABELS "unit")

# Phase 2: mapping core (flat scalar classes).
add_executable(ili2db_mapping_options_test unit/mapping_options_test.cpp)
target_link_libraries(ili2db_mapping_options_test PRIVATE ili2db::mapping)
target_include_directories(ili2db_mapping_options_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_mapping_options_test)
add_test(NAME ili2db_mapping_options COMMAND ili2db_mapping_options_test)
set_tests_properties(ili2db_mapping_options PROPERTIES LABELS "unit")

add_executable(ili2db_naming_test unit/naming_test.cpp)
target_link_libraries(ili2db_naming_test PRIVATE ili2db::mapping)
target_include_directories(ili2db_naming_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_naming_test)
add_test(NAME ili2db_naming COMMAND ili2db_naming_test)
set_tests_properties(ili2db_naming PROPERTIES LABELS "unit")

add_executable(ili2db_mapping_flat_test unit/mapping_flat_test.cpp)
target_link_libraries(ili2db_mapping_flat_test PRIVATE ili2db::mapping)
target_include_directories(ili2db_mapping_flat_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_mapping_flat_test)
add_test(NAME ili2db_mapping_flat COMMAND ili2db_mapping_flat_test)
set_tests_properties(ili2db_mapping_flat PROPERTIES LABELS "unit")

add_executable(ili2db_mapping_validator_test
    unit/mapping_validator_test.cpp)
target_link_libraries(ili2db_mapping_validator_test PRIVATE ili2db::mapping)
target_include_directories(ili2db_mapping_validator_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_mapping_validator_test)
add_test(NAME ili2db_mapping_validator COMMAND ili2db_mapping_validator_test)
set_tests_properties(ili2db_mapping_validator PROPERTIES LABELS "unit")

add_executable(ili2db_mapping_corpus_test unit/mapping_corpus_test.cpp)
target_link_libraries(ili2db_mapping_corpus_test PRIVATE ili2db::mapping)
target_include_directories(ili2db_mapping_corpus_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
target_compile_definitions(ili2db_mapping_corpus_test PRIVATE
    ILI2DB_TEST_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/cases")
ili2db_set_warnings(ili2db_mapping_corpus_test)
add_test(NAME ili2db_mapping_corpus COMMAND ili2db_mapping_corpus_test)
set_tests_properties(ili2db_mapping_corpus PROPERTIES LABELS "unit")

# CLI golden test: inspect-mapping must match the reviewed goldens for both
# backends, and negative cases must fail closed through the CLI.
if(ILI2DB_BUILD_CLI)
    add_test(
        NAME ili2db_inspect_mapping_cli_golden
        COMMAND "${CMAKE_COMMAND}"
            "-DILI2DB_CLI_ILI2PG=$<TARGET_FILE:ili2pg>"
            "-DILI2DB_TEST_CASES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/cases"
            -P "${PROJECT_SOURCE_DIR}/cmake/run_inspect_mapping_golden_test.cmake"
    )
    set_tests_properties(ili2db_inspect_mapping_cli_golden PROPERTIES
        LABELS "cli;golden"
    )
endif()

# CLI golden test: the inspect-model command output must match the reviewed
# golden files byte for byte.
if(ILI2DB_BUILD_CLI)
    add_test(
        NAME ili2db_inspect_model_cli_golden
        COMMAND "${CMAKE_COMMAND}"
            "-DILI2DB_CLI_ILI2PG=$<TARGET_FILE:ili2pg>"
            "-DILI2DB_TEST_CASES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/cases"
            -P "${PROJECT_SOURCE_DIR}/cmake/run_inspect_model_golden_test.cmake"
    )
    set_tests_properties(ili2db_inspect_model_cli_golden PROPERTIES
        LABELS "cli;golden"
    )
endif()

# CLI smoke test: the native frontends must start locally, print useful
# version/doctor output and fail cleanly on unknown commands.
if(ILI2DB_BUILD_CLI)
    add_test(
        NAME ili2db_cli_canary
        COMMAND "${CMAKE_COMMAND}"
            "-DILI2DB_CLI_ILI2PG=$<TARGET_FILE:ili2pg>"
            "-DILI2DB_CLI_ILI2GPKG=$<TARGET_FILE:ili2gpkg>"
            "-DILI2DB_CLI_ILI2DB=$<TARGET_FILE:ili2db>"
            "-DILI2DB_EXPECTED_VERSION=${PROJECT_VERSION}"
            "-DILI2DB_CONSUMER_EXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
            -P "${PROJECT_SOURCE_DIR}/cmake/run_cli_canary_test.cmake"
    )
    set_tests_properties(ili2db_cli_canary PROPERTIES LABELS "cli")
endif()

# Architecture guard: consumes the marker written by
# ili2db_check_module_dependencies() at configure time (that function blocks
# the build on violations; this test makes the state visible in ctest).
add_test(
    NAME ili2db_module_dependency_rules
    COMMAND "${CMAKE_COMMAND}"
        "-DILI2DB_MARKER_FILE=${PROJECT_BINARY_DIR}/module-dependency-check.txt"
        -P "${PROJECT_SOURCE_DIR}/cmake/check_module_dependencies.cmake"
)
set_tests_properties(ili2db_module_dependency_rules PROPERTIES
    LABELS "architecture"
)

# Installed-package consumer test (registered by ili2db_configure_packaging
# when ILI2DB_ENABLE_INSTALL is ON): a separate test project finds the
# installed ili2db package and links against it.

# Java-oracle differential tests (07 §8): skip themselves when the
# prerequisites (JDK <= 17, Java ili2db bindist, Docker PostGIS) are
# missing.
if(ILI2DB_BUILD_CLI)
    set(ILI2DB_ORACLE_DIST "" CACHE PATH
        "Java ili2db bindist directory for the oracle differential tests")
    if(NOT ILI2DB_ORACLE_DIST STREQUAL "")
        add_test(
            NAME ili2db_oracle_compare
            COMMAND "${PROJECT_SOURCE_DIR}/test/oracle/run-oracle-tests.sh"
                "${ILI2DB_ORACLE_DIST}"
                "${CMAKE_CURRENT_SOURCE_DIR}/cases"
                "$<TARGET_FILE:ili2pg>"
        )
        set_tests_properties(ili2db_oracle_compare PROPERTIES
            LABELS "oracle"
            SKIP_RETURN_CODE 77
        )
    endif()
endif()

# Phase 4: local geometry codecs and geometry mapping.
add_executable(ili2db_wkb_golden_test unit/wkb_golden_test.cpp)
target_link_libraries(ili2db_wkb_golden_test PRIVATE ili2db::geometry)
target_include_directories(ili2db_wkb_golden_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_wkb_golden_test)
add_test(NAME ili2db_wkb_golden COMMAND ili2db_wkb_golden_test)
set_tests_properties(ili2db_wkb_golden PROPERTIES LABELS "unit")

add_executable(ili2db_wkb_roundtrip_test unit/wkb_roundtrip_test.cpp)
target_link_libraries(ili2db_wkb_roundtrip_test PRIVATE
    ili2db::geometry iox::geometry)
target_include_directories(ili2db_wkb_roundtrip_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_wkb_roundtrip_test)
add_test(NAME ili2db_wkb_roundtrip COMMAND ili2db_wkb_roundtrip_test)
set_tests_properties(ili2db_wkb_roundtrip PROPERTIES LABELS "unit")

add_executable(ili2db_gpkg_codec_test unit/gpkg_codec_test.cpp)
target_link_libraries(ili2db_gpkg_codec_test PRIVATE ili2db::gpkg)
target_include_directories(ili2db_gpkg_codec_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_gpkg_codec_test)
add_test(NAME ili2db_gpkg_codec COMMAND ili2db_gpkg_codec_test)
set_tests_properties(ili2db_gpkg_codec PROPERTIES LABELS "unit")

add_executable(ili2db_mapping_geometry_test unit/mapping_geometry_test.cpp)
target_link_libraries(ili2db_mapping_geometry_test PRIVATE ili2db::mapping)
target_include_directories(ili2db_mapping_geometry_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_mapping_geometry_test)
add_test(NAME ili2db_mapping_geometry COMMAND ili2db_mapping_geometry_test)
set_tests_properties(ili2db_mapping_geometry PROPERTIES LABELS "unit")

# Phase 5: schema IR, SchemaLowerer, MappingCatalog and the PostgreSQL
# backend. Pure unit tests first (no Docker, no connection).
add_executable(ili2db_schema_lowerer_test unit/schema_lowerer_test.cpp)
target_link_libraries(ili2db_schema_lowerer_test PRIVATE ili2db::schema)
target_include_directories(ili2db_schema_lowerer_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_schema_lowerer_test)
add_test(NAME ili2db_schema_lowerer COMMAND ili2db_schema_lowerer_test)
set_tests_properties(ili2db_schema_lowerer PROPERTIES LABELS "unit")

add_executable(ili2db_mapping_catalog_test unit/mapping_catalog_test.cpp)
target_link_libraries(ili2db_mapping_catalog_test PRIVATE ili2db::mapping)
target_include_directories(ili2db_mapping_catalog_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_mapping_catalog_test)
add_test(NAME ili2db_mapping_catalog COMMAND ili2db_mapping_catalog_test)
set_tests_properties(ili2db_mapping_catalog PROPERTIES LABELS "unit")

# DDL golden test needs the postgres dialect (registered with the backend).
if(ILI2DB_ENABLE_POSTGRES)
    add_executable(ili2db_ddl_golden_test unit/ddl_golden_test.cpp)
    target_link_libraries(ili2db_ddl_golden_test PRIVATE ili2db::postgres)
    target_include_directories(ili2db_ddl_golden_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/support")
    target_compile_definitions(ili2db_ddl_golden_test PRIVATE
        ILI2DB_TEST_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/cases")
    ili2db_set_warnings(ili2db_ddl_golden_test)
    add_test(NAME ili2db_ddl_golden COMMAND ili2db_ddl_golden_test)
    set_tests_properties(ili2db_ddl_golden PROPERTIES LABELS "unit;golden")

    # PostgreSQL integration tests (12-local-cli-and-docker-development.md
    # §5.2): the test binary and the local ili2pg executable run on the host
    # against the pinned Docker-PostGIS instance; the wrapper script skips
    # itself (77) when Docker is not available.
    add_executable(ili2db_pg_create_schema_test
        integration/pg_create_schema_test.cpp)
    target_link_libraries(ili2db_pg_create_schema_test PRIVATE
        ili2db::postgres
        ili2db::metadata
        ili2db::schema
        ili2db::mapping
        ili2db::model)
    target_include_directories(ili2db_pg_create_schema_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/support")
    ili2db_set_warnings(ili2db_pg_create_schema_test)

    add_executable(ili2db_pg_import_test integration/pg_import_test.cpp)
    target_link_libraries(ili2db_pg_import_test PRIVATE
        ili2db::postgres
        ili2db::metadata
        ili2db::schema
        ili2db::transfer
        ili2db::mapping
        ili2db::model
        ili2db::geometry
        iox::ilic
        iox::xtf)
    target_include_directories(ili2db_pg_import_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/support")
    ili2db_set_warnings(ili2db_pg_import_test)

    add_executable(ili2db_pg_roundtrip_test integration/pg_roundtrip_test.cpp)
    target_link_libraries(ili2db_pg_roundtrip_test PRIVATE
        ili2db::postgres
        ili2db::metadata
        ili2db::schema
        ili2db::transfer
        ili2db::mapping
        ili2db::model
        ili2db::geometry
        iox::ilic
        iox::xtf)
    target_include_directories(ili2db_pg_roundtrip_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/support")
    ili2db_set_warnings(ili2db_pg_roundtrip_test)

    if(ILI2DB_ENABLE_GPKG)
        add_executable(ili2db_gpkg_import_test integration/gpkg_import_test.cpp)
        target_link_libraries(ili2db_gpkg_import_test PRIVATE
            ili2db::gpkg
            ili2db::metadata
            ili2db::schema
            ili2db::transfer
            ili2db::mapping
            ili2db::model
            ili2db::geometry
            iox::ilic
            iox::xtf)
        target_include_directories(ili2db_gpkg_import_test PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/support")
        ili2db_set_warnings(ili2db_gpkg_import_test)
        if(ILI2DB_BUILD_CLI)
            add_test(
                NAME ili2db_gpkg_integration
                COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/integration/run-gpkg-integration.sh"
                    "$<TARGET_FILE:ili2db_gpkg_import_test>"
                    "$<TARGET_FILE:ili2gpkg>"
            )
            set_tests_properties(ili2db_gpkg_integration PROPERTIES
                LABELS "integration-gpkg"
            )
        else()
            add_test(NAME ili2db_gpkg_import COMMAND ili2db_gpkg_import_test)
            set_tests_properties(ili2db_gpkg_import PROPERTIES
                LABELS "integration-gpkg")
        endif()
    endif()

    if(ILI2DB_BUILD_CLI)
        add_test(
            NAME ili2db_pg_integration
            COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/integration/run-pg-integration.sh"
                "$<TARGET_FILE:ili2db_pg_create_schema_test>"
                "$<TARGET_FILE:ili2db_pg_import_test>"
                "$<TARGET_FILE:ili2db_pg_roundtrip_test>"
                "$<TARGET_FILE:ili2pg>"
        )
        set_tests_properties(ili2db_pg_integration PROPERTIES
            LABELS "integration-postgres"
            SKIP_RETURN_CODE 77
        )
    endif()
endif()

# Phase 6: transfer layer (import). Pure unit tests first.
add_executable(ili2db_value_codec_test unit/value_codec_test.cpp)
target_link_libraries(ili2db_value_codec_test PRIVATE ili2db::transfer)
target_include_directories(ili2db_value_codec_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
ili2db_set_warnings(ili2db_value_codec_test)
add_test(NAME ili2db_value_codec COMMAND ili2db_value_codec_test)
set_tests_properties(ili2db_value_codec PROPERTIES LABELS "unit")

add_executable(ili2db_object_row_encoder_test unit/object_row_encoder_test.cpp)
target_link_libraries(ili2db_object_row_encoder_test PRIVATE
    ili2db::transfer)
target_include_directories(ili2db_object_row_encoder_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support")
if(ILI2DB_ENABLE_POSTGRES)
    target_compile_definitions(ili2db_object_row_encoder_test PRIVATE
        ILI2DB_HAS_POSTGRES=1)
else()
    target_compile_definitions(ili2db_object_row_encoder_test PRIVATE
        ILI2DB_HAS_POSTGRES=0)
endif()
ili2db_set_warnings(ili2db_object_row_encoder_test)
add_test(NAME ili2db_object_row_encoder COMMAND ili2db_object_row_encoder_test)
set_tests_properties(ili2db_object_row_encoder PROPERTIES LABELS "unit")

if(ILI2DB_ENABLE_POSTGRES)
    target_link_libraries(ili2db_object_row_encoder_test PRIVATE
        ili2db::postgres)
endif()

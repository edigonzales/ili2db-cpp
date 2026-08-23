# Phase 0 examples: minimal usage of the ili2db-cpp public API and of the
# dependency chain. Kept deliberately tiny; they double as build verification.

add_executable(ili2db_example_core core-api-example.cpp)
target_link_libraries(ili2db_example_core PRIVATE ili2db::core)
ili2db_set_warnings(ili2db_example_core)
add_test(NAME ili2db_example_core COMMAND ili2db_example_core)
set_tests_properties(ili2db_example_core PROPERTIES LABELS "example")

add_executable(ili2db_example_compile_model compile-model-example.cpp)
target_link_libraries(ili2db_example_compile_model PRIVATE
    ili2db::model iox::ilic)
ili2db_set_warnings(ili2db_example_compile_model)
add_test(NAME ili2db_example_compile_model COMMAND ili2db_example_compile_model)
set_tests_properties(ili2db_example_compile_model PROPERTIES LABELS "example")

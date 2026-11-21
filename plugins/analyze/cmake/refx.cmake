# The reference FX contract (ADR-0339): report sonora.refx/1, its JSON schema,
# the pipeline seams and their fakes. Header-only; the analysis lands in PR-1.
add_executable(test_analyze_refx_contract tests/test_refx_contract.cpp)
target_link_libraries(test_analyze_refx_contract PRIVATE sonora_analyze)
target_compile_definitions(test_analyze_refx_contract PRIVATE
  REFX_SCHEMA="${CMAKE_SOURCE_DIR}/docs/schemas/refx-1.schema.json")
add_test(NAME analyze_refx_contract COMMAND test_analyze_refx_contract)
set_tests_properties(analyze_refx_contract PROPERTIES LABELS analyze)

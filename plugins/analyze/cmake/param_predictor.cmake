# The tone parameter predictor contract (ADR-0310): the warm-start seam, its
# fakes and the contract test. Header-only; the ORT runtime lands in PR-B.
add_executable(test_analyze_param_predictor_contract tests/test_param_predictor_contract.cpp)
target_link_libraries(test_analyze_param_predictor_contract PRIVATE sonora_analyze)
add_test(NAME analyze_param_predictor_contract COMMAND test_analyze_param_predictor_contract)
set_tests_properties(analyze_param_predictor_contract PROPERTIES LABELS analyze)

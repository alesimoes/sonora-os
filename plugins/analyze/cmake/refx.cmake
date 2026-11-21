# The reference FX contract (ADR-0339): report sonora.refx/1, its JSON schema,
# the pipeline seams and their fakes (header-only), and PR-1's classical
# descriptors (width, reverb, modulation) and the leakage estimator.
target_sources(sonora_analyze PRIVATE
  src/refx/refx_leak.cpp
  src/refx/refx_modulation.cpp
  src/refx/refx_reverb.cpp
  src/refx/refx_signal.cpp
  src/refx/refx_width.cpp)
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/refx)

add_executable(test_analyze_refx_contract tests/test_refx_contract.cpp)
target_link_libraries(test_analyze_refx_contract PRIVATE sonora_analyze)
target_compile_definitions(test_analyze_refx_contract PRIVATE
  REFX_SCHEMA="${CMAKE_SOURCE_DIR}/docs/schemas/refx-1.schema.json")
add_test(NAME analyze_refx_contract COMMAND test_analyze_refx_contract)
set_tests_properties(analyze_refx_contract PROPERTIES LABELS analyze)

# One test per area on synthetic stems (label `analyze`, like the contract
# test; the module is Linux-only, so none is in `sonora_portable`).
sonora_tonematch_test(refx_width test_refx_width.cpp)
sonora_tonematch_test(refx_reverb test_refx_reverb.cpp)
sonora_tonematch_test(refx_modulation test_refx_modulation.cpp)
sonora_tonematch_test(refx_leak test_refx_leak.cpp)

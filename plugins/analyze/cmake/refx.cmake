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

# ADR-0350: the online reference seam (UrlPolicy, OnlinePolicy, fetcher and
# its fake, header-only) and the `source` amendment. No network, no process;
# tests/data/fake-ytdlp.sh is the stand-in downloader for the UI edge's tests.
add_executable(test_analyze_refx_online_contract tests/test_refx_online_contract.cpp)
target_link_libraries(test_analyze_refx_online_contract PRIVATE sonora_analyze)
target_compile_definitions(test_analyze_refx_online_contract PRIVATE
  REFX_SCHEMA="${CMAKE_SOURCE_DIR}/docs/schemas/refx-1.schema.json")
add_test(NAME analyze_refx_online_contract COMMAND test_analyze_refx_online_contract)
set_tests_properties(analyze_refx_online_contract PROPERTIES LABELS analyze)

# ADR-0350 §5: the lossy_v1 grade policy (header-only), applied by
# `reference-fx --source-kind online_lossy`.
add_executable(test_analyze_refx_lossy_policy tests/test_refx_lossy_policy.cpp)
target_link_libraries(test_analyze_refx_lossy_policy PRIVATE sonora_analyze)
add_test(NAME analyze_refx_lossy_policy COMMAND test_analyze_refx_lossy_policy)
set_tests_properties(analyze_refx_lossy_policy PROPERTIES LABELS analyze)

# One test per area on synthetic stems (label `analyze`, like the contract
# test; the module is Linux-only, so none is in `sonora_portable`).
sonora_tonematch_test(refx_width test_refx_width.cpp)
sonora_tonematch_test(refx_reverb test_refx_reverb.cpp)
sonora_tonematch_test(refx_modulation test_refx_modulation.cpp)
sonora_tonematch_test(refx_leak test_refx_leak.cpp)

# PR-1 rest: the analysis-by-synthesis search (our reverb, chorus and imager
# through the tonematch renderer's extra_processor seam), its grades, and the
# `sonora-analyze reference-fx` command (app/cmd_refx.cpp, picked up by the
# command loop in CMakeLists.txt).
target_sources(sonora_analyze PRIVATE
  src/refx/refx_fit.cpp
  src/refx/refx_renderer.cpp
  src/refx/refx_search.cpp
  src/refx/refx_slots.cpp
  src/refx/refx_sources.cpp)
target_link_libraries(sonora_analyze PUBLIC sonora_native_reverb sonora_native_chorus PRIVATE sonora_sha256)

sonora_tonematch_test(refx_search test_refx_search.cpp)
sonora_tonematch_test(refx_command test_refx_command.cpp app/cmd_refx.cpp)
target_include_directories(test_analyze_refx_command PRIVATE app)
target_link_libraries(test_analyze_refx_command PRIVATE sonora_sha256)
sonora_analyze_cli_test(analyze_cli_refx_usage 2 "usage: sonora-analyze reference-fx" reference-fx)

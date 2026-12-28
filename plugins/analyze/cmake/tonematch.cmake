# The tonematch pass (ADR-0309): sources, the command's dependencies and the
# tests. Included from plugins/analyze/CMakeLists.txt. app/cmd_tonematch.cpp
# replaces its stub by existing (the stub's CLI test goes with it, below).
target_sources(sonora_analyze PRIVATE
  src/tonematch/capture_probe.cpp
  src/tonematch/chain_renderer.cpp
  src/tonematch/cma_es.cpp
  src/tonematch/tone_audio.cpp
  src/tonematch/tone_dynamics.cpp
  src/tonematch/tone_extractor.cpp
  src/tonematch/tone_harmonics.cpp
  src/tonematch/tone_isolate.cpp
  src/tonematch/tone_mfcc.cpp
  src/tonematch/tone_searcher.cpp
  src/tonematch/tone_spectrum.cpp
  src/tonematch/tonematch_pipeline.cpp)
# The pass's own headers, reachable by name, not part of the contract.
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/tonematch)
# The renderer drives the same processors the host does (ADR-0309 §4); the
# notes come from common/pitch's YIN and the isolation from common/stems.
target_link_libraries(sonora_analyze
  PUBLIC sonora_native_eq sonora_native_multiband sonora_native_gate sonora_native_transient sonora_native_compressor sonora_native_saturator sonora_native_cab sonora_native_amp sonora_audiofile
  PRIVATE sonora_native_ampcab_nam sonora_native_ampcab_cards sonora_pitch sonora_stems)

get_filename_component(_tm_ampcab ${CMAKE_CURRENT_SOURCE_DIR}/../native/ampcab ABSOLUTE)
get_filename_component(_tm_repo ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
set(_tm_defs
  SONORA_TONE_DEFAULT_CAPTURES="${_tm_ampcab}/captures"
  SONORA_TONE_DEFAULT_CARDS="${_tm_repo}/brain/models")

# One test per area. Labelled `analyze` (the root labels no plugins/analyze
# test yet); SONORA_DSP_QUICK=1 runs fewer evaluations (CI), the nightly runs
# all. Not in `sonora_portable`: the module is Linux-only (common/model).
function(sonora_tonematch_test name source)
  add_executable(test_analyze_${name} tests/${source} ${ARGN})
  target_include_directories(test_analyze_${name} PRIVATE tests)
  target_link_libraries(test_analyze_${name} PRIVATE sonora_analyze sonora_audiofile sonora_json sonora_dsp)
  add_test(NAME analyze_${name} COMMAND test_analyze_${name})
  set_tests_properties(analyze_${name} PROPERTIES LABELS analyze)
endfunction()

sonora_tonematch_test(tonematch_features test_tonematch_features.cpp)
target_compile_definitions(test_analyze_tonematch_features PRIVATE
  TONEMATCH_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/tonematch")
sonora_tonematch_test(tonematch_renderer test_tonematch_renderer.cpp)
sonora_tonematch_test(tonematch_search test_tonematch_search.cpp)
# The command's source is compiled into its test (like test_key): the exit
# codes and the cancel flag run without a subprocess.
sonora_tonematch_test(tonematch_command test_tonematch_command.cpp app/cmd_tonematch.cpp)
target_include_directories(test_analyze_tonematch_command PRIVATE app)
# The test asserts the "no captures installed" report, so it must not read the
# repository's captures: a PR that ships a trained model (ADR-0322) made it
# fail. A fixture manifest with no entries stands in, whatever main holds.
target_compile_definitions(test_analyze_tonematch_command PRIVATE
  SONORA_TEST_BUDGET_OVERRIDE
  SONORA_TONE_DEFAULT_CAPTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/tonematch_no_captures"
  SONORA_TONE_DEFAULT_CARDS="${_tm_repo}/brain/models")
# Timing by nature: serial, with the `timing` label. It skips (77) in a
# sanitizer build, where a time bar means nothing (root SONORA_SANITIZED).
sonora_tonematch_test(tonematch_budget test_tonematch_budget.cpp)
target_compile_definitions(test_analyze_tonematch_budget PRIVATE SONORA_SANITIZED=$<BOOL:${SONORA_SANITIZED}>)
set_tests_properties(analyze_tonematch_budget PROPERTIES LABELS "analyze;timing" RUN_SERIAL TRUE SKIP_RETURN_CODE 77)

# The binary's own messages, with the exit code (the unit test above sees only
# the code). `env -u`: a developer's SONORA_STEMS_MODEL must not turn the
# "no model" case into a run.
function(sonora_tonematch_cli_test name rc text)
  add_test(NAME ${name} COMMAND env -u SONORA_STEMS_MODEL sh -c "${_sonora_analyze_expect}"
           $<TARGET_FILE:sonora-analyze> tonematch ${ARGN})
  set_tests_properties(${name} PROPERTIES LABELS analyze ENVIRONMENT "EXPECT_RC=${rc};EXPECT_TEXT=${text}")
endfunction()
sonora_tonematch_cli_test(analyze_cli_tonematch_usage 2 "usage: sonora-analyze tonematch")
sonora_tonematch_cli_test(analyze_cli_tonematch_region 2 "the region must be 5 to 30 seconds"
  ref.wav --region 0:3 --di di.wav)
sonora_tonematch_cli_test(analyze_cli_tonematch_kick 1 "class 'kick' is matched by tonematch-drum (ADR-0325)"
  ref.wav --region 0:10 --di di.wav --class kick)
sonora_tonematch_cli_test(analyze_cli_tonematch_ml 1 "ml stem model not installed"
  ref.wav --region 0:10 --di di.wav --isolate ml)
sonora_tonematch_cli_test(analyze_cli_tonematch_missing 1 "nothing.wav"
  nothing.wav --region 0:10 --di nothing_di.wav --isolate none)

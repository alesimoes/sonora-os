# The Mix Balance pass (ADR-0315): the analysis, the search and the planner.
# Included from plugins/analyze/CMakeLists.txt after cmake/tonematch.cmake,
# whose renderer, CMA-ES core and test function it reuses.
# app/cmd_mixbalance.cpp replaces its stub by existing (the stub's CLI test
# goes with it).
target_sources(sonora_analyze PRIVATE
  src/mix_balance/mb_candidate.cpp
  src/mix_balance/mb_cma.cpp
  src/mix_balance/mb_eq_model.cpp
  src/mix_balance/mb_extractor.cpp
  src/mix_balance/mb_levels.cpp
  src/mix_balance/mb_manifest.cpp
  src/mix_balance/mb_measure.cpp
  src/mix_balance/mb_model.cpp
  src/mix_balance/mb_plan.cpp
  src/mix_balance/mb_searcher.cpp
  src/mix_balance/mb_spectrogram.cpp
  src/mix_balance/mb_stage_bus.cpp
  src/mix_balance/mb_stage_masking.cpp
  src/mix_balance/mb_targets.cpp)
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/mix_balance)

# The provisional genre table (ADR-0315 §3) sits next to the binary like the
# mastering rules, and is installed beside them.
add_custom_command(TARGET sonora-analyze POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:sonora-analyze>/data
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/data/mix_targets.json
          $<TARGET_FILE_DIR:sonora-analyze>/data/mix_targets.json)
install(FILES data/mix_targets.json DESTINATION share/sonora/analyze)

# One test per area, on the same function as the tonematch tests (label
# `analyze`; the module is Linux-only, so none is in `sonora_portable`).
set(_mb_targets_def MIXBALANCE_TARGETS="${CMAKE_CURRENT_SOURCE_DIR}/data/mix_targets.json")
sonora_tonematch_test(mixbalance_measure test_mixbalance_measure.cpp)
target_compile_definitions(test_analyze_mixbalance_measure PRIVATE ${_mb_targets_def}
  MIXBALANCE_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/mixbalance")
sonora_tonematch_test(mixbalance_search test_mixbalance_search.cpp)
sonora_tonematch_test(mixbalance_plan test_mixbalance_plan.cpp)
# The command's source is compiled into its test: the exit codes and the
# cancel flag run without a subprocess.
sonora_tonematch_test(mixbalance_command test_mixbalance_command.cpp app/cmd_mixbalance.cpp)
target_include_directories(test_analyze_mixbalance_command PRIVATE app)
target_compile_definitions(test_analyze_mixbalance_command PRIVATE ${_mb_targets_def})
# Names, roles and floor faders of a real session's manifest.
sonora_tonematch_test(mixbalance_manifest test_mixbalance_manifest.cpp app/cmd_mixbalance.cpp)
target_include_directories(test_analyze_mixbalance_manifest PRIVATE app)
target_compile_definitions(test_analyze_mixbalance_manifest PRIVATE ${_mb_targets_def})
# Fader moves: which, how far, and none when the mix already matches.
sonora_tonematch_test(mixbalance_levels test_mixbalance_levels.cpp app/cmd_mixbalance.cpp)
target_include_directories(test_analyze_mixbalance_levels PRIVATE app)
target_compile_definitions(test_analyze_mixbalance_levels PRIVATE ${_mb_targets_def})
# Which clashes are cut for and when Auto may pick speech (owner defaults).
sonora_tonematch_test(mixbalance_mask_rule test_mixbalance_mask_rule.cpp)
target_compile_definitions(test_analyze_mixbalance_mask_rule PRIVATE ${_mb_targets_def})
# Wall-clock by nature: serial, with the `timing` label.
sonora_tonematch_test(mixbalance_budget test_mixbalance_budget.cpp)
set_tests_properties(analyze_mixbalance_budget PROPERTIES LABELS "analyze;timing" RUN_SERIAL TRUE)

# The binary's own message and exit code (the unit test sees only the code).
add_test(NAME analyze_cli_mixbalance_usage COMMAND sh -c "${_sonora_analyze_expect}" $<TARGET_FILE:sonora-analyze> mixbalance)
set_tests_properties(analyze_cli_mixbalance_usage PROPERTIES LABELS analyze
  ENVIRONMENT "EXPECT_RC=2;EXPECT_TEXT=usage: sonora-analyze mixbalance")
add_test(NAME analyze_cli_mixbalance_missing COMMAND sh -c "${_sonora_analyze_expect}" $<TARGET_FILE:sonora-analyze>
         mixbalance --tracks nothing.json)
set_tests_properties(analyze_cli_mixbalance_missing PROPERTIES LABELS analyze
  ENVIRONMENT "EXPECT_RC=1;EXPECT_TEXT=nothing.json")

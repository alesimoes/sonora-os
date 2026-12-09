# Sync Tracks (ADR-0353; design brain/research/sync-tracks-algorithm.md):
# the report contract, the analysis and its tests. app/cmd_synctracks.cpp is
# the subcommand (`sync-tracks`). The session is rendered through the
# vocalglue pass's bed renderer (vocalglue.cmake).
target_sources(sonora_analyze PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/sync_report.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/sync_report_phase2.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/onsets.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/foreign.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/copy_rule.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/tempo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/matching.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/fit.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/joins.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/unit_sync.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/song.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/live_tempo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/simple_sync.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/live_kit.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/live_level2.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/work_pool.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/sync_pipeline.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/kit_view.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/grid_mode.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/units.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/guitar_curves.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/guitar_unit.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/guitar_zones.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/guitar_rules.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/same_source.cpp
  # Phase 2, the drum analysis (design 18.1 to 18.6, 18.8's filler).
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/drum_roles.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_names.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/drum_beats.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/drum_grid.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/drum_windows.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/drum_runover.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/drum_analysis.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/drum_inputs.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/phase2_fill.cpp)

# Validation scenarios (brain/research/sync-tracks-validation.md), one suite
# per behaviour area.
foreach(_suite offsets foreign fit joins groups tempo invariants threads gtrgen gtrsel scan level2 kitref)
  add_executable(test_analyze_synctracks_${_suite} tests/test_synctracks_${_suite}.cpp)
  target_include_directories(test_analyze_synctracks_${_suite} PRIVATE tests)
  target_link_libraries(test_analyze_synctracks_${_suite} PRIVATE sonora_analyze sonora_dsp)
  add_test(NAME analyze_synctracks_${_suite} COMMAND test_analyze_synctracks_${_suite})
  set_tests_properties(analyze_synctracks_${_suite} PROPERTIES LABELS analyze)
endforeach()

# Proof of concept (ADR-0353 amendment, owner 2026-12-01): the guitar
# alignment does not work yet. Its suites, and S14 and S21e at 140 bpm (run
# from their suites' executables with --poc), carry the label "poc": built
# and run by the nightly and reported there, left out of the PR gate by that
# label alone (tools/micro-build-entrypoint.sh GATE_LE). Bounds unchanged.
foreach(_suite guitar gtrrules)
  add_executable(test_poc_analyze_synctracks_${_suite} tests/test_synctracks_${_suite}.cpp)
  target_include_directories(test_poc_analyze_synctracks_${_suite} PRIVATE tests)
  target_link_libraries(test_poc_analyze_synctracks_${_suite} PRIVATE sonora_analyze sonora_dsp)
  add_test(NAME poc_analyze_synctracks_${_suite} COMMAND test_poc_analyze_synctracks_${_suite})
  set_tests_properties(poc_analyze_synctracks_${_suite} PROPERTIES LABELS "analyze;poc")
endforeach()
foreach(_suite joins foreign)
  add_test(NAME poc_analyze_synctracks_${_suite} COMMAND test_analyze_synctracks_${_suite} --poc)
  set_tests_properties(poc_analyze_synctracks_${_suite} PROPERTIES LABELS "analyze;poc")
endforeach()

# The owner's real session (live band, no click): skipped (77) where its
# private audio is absent, which is every CI runner (SONORA_REAL_STEMS).
add_executable(test_analyze_synctracks_real tests/test_synctracks_real.cpp)
target_include_directories(test_analyze_synctracks_real PRIVATE tests)
target_link_libraries(test_analyze_synctracks_real PRIVATE sonora_analyze sonora_audiofile sonora_json sonora_dsp)
add_test(NAME analyze_synctracks_real COMMAND test_analyze_synctracks_real)
set_tests_properties(analyze_synctracks_real PROPERTIES LABELS analyze SKIP_RETURN_CODE 77)

sonora_analyze_cli_test(analyze_cli_synctracks_usage 2 "usage: sonora-analyze sync-tracks" sync-tracks)
sonora_analyze_cli_test(analyze_cli_synctracks_kit_needs_align 2 "usage: sonora-analyze sync-tracks" sync-tracks --session /nonexistent-sync-session --kit 1)
sonora_analyze_cli_test(analyze_cli_synctracks_missing 1 "sonora-analyze:" sync-tracks --session /nonexistent-sync-session)

# The owner's budget: 40 tracks x 5 min in 180 s, under 1 GB. Wall clock by
# explicit request, so it is `slow;timing`, serial, out of the quick gate.
add_executable(test_analyze_synctracks_budget tests/test_synctracks_budget.cpp)
target_include_directories(test_analyze_synctracks_budget PRIVATE tests)
target_link_libraries(test_analyze_synctracks_budget PRIVATE sonora_analyze sonora_dsp)
add_test(NAME analyze_synctracks_budget COMMAND test_analyze_synctracks_budget)
set_tests_properties(analyze_synctracks_budget PROPERTIES LABELS "analyze;slow;timing" RUN_SERIAL TRUE)

# The window cut's ramp refinement (ADR-0353 "Window price"): synthetic
# beats, no audio, quick.
add_executable(test_analyze_synctracks_phase2_ramp tests/test_synctracks_phase2_ramp.cpp)
target_include_directories(test_analyze_synctracks_phase2_ramp PRIVATE tests)
target_link_libraries(test_analyze_synctracks_phase2_ramp PRIVATE sonora_analyze sonora_dsp)
add_test(NAME analyze_synctracks_phase2_ramp COMMAND test_analyze_synctracks_phase2_ramp)
set_tests_properties(analyze_synctracks_phase2_ramp PROPERTIES LABELS analyze)

# Phase 2, the kit planner (design 18.5 to 18.7): the kit as one group,
# Minimal by default, run-overs, the others following the moved heads.
target_sources(sonora_analyze PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_rules.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_check.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_pieces.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_plan.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_stage.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_gesture.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_gesture_attacks.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_return.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_input.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/phase2/kit_report.cpp)

foreach(_suite kit_rules kit_off kit_joins kit_gesture kit_return)
  add_executable(test_analyze_synctracks_${_suite} tests/test_synctracks_${_suite}.cpp)
  target_include_directories(test_analyze_synctracks_${_suite} PRIVATE tests)
  target_link_libraries(test_analyze_synctracks_${_suite} PRIVATE sonora_analyze sonora_dsp)
  add_test(NAME analyze_synctracks_${_suite} COMMAND test_analyze_synctracks_${_suite})
  set_tests_properties(analyze_synctracks_${_suite} PROPERTIES LABELS analyze)
endforeach()

# D12 to D14 run 70 s scenes (validation, Phase 2): their own target, slow.
add_executable(test_analyze_synctracks_kit_pipeline tests/test_synctracks_kit_pipeline.cpp)
target_include_directories(test_analyze_synctracks_kit_pipeline PRIVATE tests)
target_link_libraries(test_analyze_synctracks_kit_pipeline PRIVATE sonora_analyze sonora_dsp)
add_test(NAME analyze_synctracks_kit_pipeline COMMAND test_analyze_synctracks_kit_pipeline)
set_tests_properties(analyze_synctracks_kit_pipeline PROPERTIES LABELS "analyze;slow")

# Phase 2 drum analysis (validation D1 to D8, D16). The drummer's songs are
# 70 s each, which the validation allows outside the 60 s suite budget:
# `slow`, their own targets. The guard (D16) is quick.
foreach(_suite phase2_steady phase2_tempo phase2_live phase2_runover phase2_roles phase2_guard phase2_fill phase2_kitnames
               phase2_firstbar)
  add_executable(test_analyze_synctracks_${_suite} tests/test_synctracks_${_suite}.cpp)
  target_include_directories(test_analyze_synctracks_${_suite} PRIVATE tests)
  target_link_libraries(test_analyze_synctracks_${_suite} PRIVATE sonora_analyze sonora_dsp)
  add_test(NAME analyze_synctracks_${_suite} COMMAND test_analyze_synctracks_${_suite})
  if(_suite STREQUAL "phase2_guard" OR _suite STREQUAL "phase2_fill" OR _suite STREQUAL "phase2_kitnames"
     OR _suite STREQUAL "phase2_firstbar")
    set_tests_properties(analyze_synctracks_${_suite} PROPERTIES LABELS analyze)
  else()
    set_tests_properties(analyze_synctracks_${_suite} PROPERTIES LABELS "analyze;slow")
  endif()
endforeach()

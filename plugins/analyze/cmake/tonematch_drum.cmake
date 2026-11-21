# The Tone Match Drum contract (ADR-0325): drum feature families, kick and
# snare profiles and gates, the hit map and HitExtractor seam, the trainer
# arguments and the report, fakes and test. The subcommand's stub is picked
# by the app loop in ../CMakeLists.txt; its CLI test is here because the
# subcommand (tonematch-drum) and the file stem (tonematch_drum) differ.
target_sources(sonora_analyze PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_drum_json.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/drum/drum_chain.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/drum/drum_dsp.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/drum/drum_flux.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/drum/drum_hit_features.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/drum/drum_hits.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/drum/drum_judge.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/drum/drum_pipeline.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/drum/profile_registry.cpp)
# The pass's own headers, reachable by name, not part of the contract.
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_LIST_DIR}/../src/drum)
target_link_libraries(sonora_analyze PUBLIC sonora_native_tonematch_drum_contract)

add_executable(test_analyze_tonematch_drum_contract
  ${CMAKE_CURRENT_LIST_DIR}/../tests/test_tonematch_drum_contract.cpp)
target_link_libraries(test_analyze_tonematch_drum_contract PRIVATE sonora_analyze)
add_test(NAME analyze_tonematch_drum_contract COMMAND test_analyze_tonematch_drum_contract)
set_tests_properties(analyze_tonematch_drum_contract PROPERTIES LABELS analyze)

# The pass's tests (plan ai.tone_match_drums_neural §7), one executable per
# area. The search cases are one ctest entry each: every one is seconds of
# real rendering, and together they would pass the minute a suite may take.
sonora_tonematch_test(drum_features test_drum_features.cpp)
add_executable(test_analyze_drum_search ${CMAKE_CURRENT_LIST_DIR}/../tests/test_drum_search.cpp)
target_include_directories(test_analyze_drum_search PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../tests)
target_link_libraries(test_analyze_drum_search PRIVATE sonora_analyze sonora_audiofile sonora_json sonora_dsp)
foreach(_case kick snare mix f0 reverb failures determinism)
  add_test(NAME analyze_drum_search_${_case} COMMAND test_analyze_drum_search ${_case})
  set_tests_properties(analyze_drum_search_${_case} PROPERTIES LABELS analyze)
endforeach()
# The command's source is compiled into its test (as tonematch's).
sonora_tonematch_test(drum_command test_drum_command.cpp app/cmd_tonematch_drum.cpp)
target_include_directories(test_analyze_drum_command PRIVATE app)

# The binary's own messages with the exit code.
sonora_analyze_cli_test(analyze_cli_tonematch_drum_usage 2 "usage: sonora-analyze tonematch-drum" tonematch-drum)
sonora_analyze_cli_test(analyze_cli_tonematch_drum_voice 1 "Voice is not in this build"
  tonematch-drum ref.wav --class kick --region 0:10 --track own.wav --session s --voice on)
sonora_analyze_cli_test(analyze_cli_tonematch_drum_missing 1 "nothing.wav"
  tonematch-drum nothing.wav --class snare --region 0:10 --track own.wav --session s)

# Tone Match Drum (ADR-0325): the contract half only. The plugin state with
# the Shape / Timbre / Voice stages, the Voice asset (reserved, ADR-0327),
# the card's `tonematch_drum` block, fakes. Control-thread code: nothing here
# is reachable from a `process`. The processor (tests/suite.cpp,
# quality.json) lands with slice D2 of planning/plans/ai.tone_match_drums_neural.md.
add_library(sonora_native_tonematch_drum_contract STATIC
  src/plugin_state.cpp
  src/voice_asset.cpp
  src/card_drum.cpp)
target_include_directories(sonora_native_tonematch_drum_contract PUBLIC include)
target_link_libraries(sonora_native_tonematch_drum_contract
  PUBLIC sonora_native_tonematch_contract sonora_json PRIVATE sonora_native_ampcab_cards)

add_executable(test_native_tonematch_drum_contract tests/test_contract.cpp)
target_link_libraries(test_native_tonematch_drum_contract PRIVATE sonora_native_tonematch_drum_contract)
add_test(NAME native_tonematch_drum_contract COMMAND test_native_tonematch_drum_contract)

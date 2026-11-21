# Tone Match, neural (ADR-0323): the contract half only. The model asset and
# its session path, the plugin's parameters and state, and the card's
# `tonematch` block. Control-thread code: nothing here is reachable from a
# `process`. The processor (tests/suite.cpp, quality.json) lands with slice
# N2 of planning/plans/ai.tone_match_neural.md.
add_library(sonora_native_tonematch_contract STATIC
  src/model_asset.cpp
  src/plugin_state.cpp
  src/card_tonematch.cpp)
target_include_directories(sonora_native_tonematch_contract PUBLIC include)
target_link_libraries(sonora_native_tonematch_contract PUBLIC sonora_json PRIVATE sonora_native_ampcab_cards)

add_executable(test_native_tonematch_contract tests/test_contract.cpp)
target_link_libraries(test_native_tonematch_contract PRIVATE sonora_native_tonematch_contract)
add_test(NAME native_tonematch_contract COMMAND test_native_tonematch_contract)

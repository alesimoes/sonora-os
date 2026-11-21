# Tone Match Drum (ADR-0325, ADR-0326, ADR-0327; plan
# ai.tone_match_drums_neural slice D2).
#
# The contract half (D0): the plugin state with the Shape / Timbre / Voice
# stages, the Voice asset (reserved, ADR-0327), the card's `tonematch_drum`
# block, fakes. Control-thread code: nothing here is reachable from a
# `process`.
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

# The processor (D2): Shape (the gate, transient, compressor and saturator
# natives, owned, and four matched bells), Timbre (the amp's network and
# hand-over, at unity), the trim EQ. Voice stays reserved. Class E for the
# whole plugin. asset_read.cpp is control-thread file I/O (standard C++17).
add_library(sonora_native_tonematch_drum STATIC
  src/tonematch_drum.cpp src/shape.cpp src/loader.cpp src/state.cpp src/asset_read.cpp)
target_include_directories(sonora_native_tonematch_drum PUBLIC include)
target_link_libraries(sonora_native_tonematch_drum
  PUBLIC sonora_native_sdk sonora_dsp sonora_native_tonematch_drum_contract
  PRIVATE sonora_native_amp sonora_native_gate sonora_native_transient sonora_native_compressor
          sonora_native_saturator sonora_native_ampcab_nam sonora_json sonora_sha256)

set(_tmd_data "${CMAKE_CURRENT_SOURCE_DIR}/../ampcab/tests/data")

add_library(sonora_native_tonematch_drum_suite STATIC tests/suite.cpp tests/suite_shape.cpp tests/suite_load.cpp)
target_link_libraries(sonora_native_tonematch_drum_suite
  PUBLIC sonora_native_tonematch_drum sonora_dsp_measure sonora_native_ampcab_nam)
target_compile_definitions(sonora_native_tonematch_drum_suite PRIVATE SONORA_TMD_TEST_DATA="${_tmd_data}")

sonora_native_quality_test(tonematch_drum)

# No heap call on the audio thread (with a model, without, and while a
# control thread swaps models); the parameter table is the contract's; the
# session asset (sha check, missing, corrupt, wrong architecture, state
# round trip, the stage strip).
add_executable(test_native_tonematch_drum_rt tests/test_rt.cpp)
target_link_libraries(test_native_tonematch_drum_rt PRIVATE sonora_native_tonematch_drum sonora_native_ampcab_nam
  Threads::Threads)
target_compile_definitions(test_native_tonematch_drum_rt PRIVATE SONORA_TMD_TEST_DATA="${_tmd_data}")
add_test(NAME native_tonematch_drum_rt COMMAND test_native_tonematch_drum_rt)

add_executable(test_native_tonematch_drum_assets tests/test_assets.cpp)
target_link_libraries(test_native_tonematch_drum_assets PRIVATE sonora_native_tonematch_drum
  sonora_native_ampcab_nam sonora_sha256)
target_compile_definitions(test_native_tonematch_drum_assets PRIVATE SONORA_TMD_TEST_DATA="${_tmd_data}")
add_test(NAME native_tonematch_drum_assets COMMAND test_native_tonematch_drum_assets)

# No LV2/VST3 bundle yet, as the amp and the guitar Tone Match: the bundle
# driver has no .nam state scenario. Until then the processor is measured
# by sonora-dsp-measure (--processor tonematch_drum) and not installed.

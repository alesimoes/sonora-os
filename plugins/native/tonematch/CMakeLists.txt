# Tone Match, neural (ADR-0323, plan ai.tone_match_neural slice N2).
#
# The contract half (N0): the model asset and its session path, the
# plugin's parameters and state, the card's `tonematch` block. Control-
# thread code: nothing here is reachable from a `process`.
add_library(sonora_native_tonematch_contract STATIC
  src/model_asset.cpp
  src/plugin_state.cpp
  src/card_tonematch.cpp)
target_include_directories(sonora_native_tonematch_contract PUBLIC include)
target_link_libraries(sonora_native_tonematch_contract PUBLIC sonora_json PRIVATE sonora_native_ampcab_cards)

add_executable(test_native_tonematch_contract tests/test_contract.cpp)
target_link_libraries(test_native_tonematch_contract PRIVATE sonora_native_tonematch_contract)
add_test(NAME native_tonematch_contract COMMAND test_native_tonematch_contract)

# The asset in the session folder: import, read with the sha checked, the
# card's licence. Control threads; standard C++17 file I/O (ADR-0008 §1).
add_library(sonora_native_tonematch_assets STATIC src/asset_store.cpp)
target_link_libraries(sonora_native_tonematch_assets
  PUBLIC sonora_native_tonematch_contract sonora_native_ampcab_nam
  PRIVATE sonora_json sonora_sha256)

# The processor: the amp's network and hand-over, the cabinet, the gate
# and the trim EQ (tonematch.h). Class E for the whole plugin.
add_library(sonora_native_tonematch STATIC src/tonematch.cpp src/loader.cpp)
target_include_directories(sonora_native_tonematch PUBLIC include)
target_link_libraries(sonora_native_tonematch
  PUBLIC sonora_native_sdk sonora_dsp
  PRIVATE sonora_native_amp sonora_native_cab sonora_native_ampcab_nam sonora_native_tonematch_assets)

set(_tm_data "${CMAKE_CURRENT_SOURCE_DIR}/../ampcab/tests/data")

add_library(sonora_native_tonematch_suite STATIC tests/suite.cpp tests/suite_load.cpp)
target_link_libraries(sonora_native_tonematch_suite
  PUBLIC sonora_native_tonematch sonora_dsp_measure sonora_native_ampcab_nam)
target_compile_definitions(sonora_native_tonematch_suite PRIVATE SONORA_TONEMATCH_TEST_DATA="${_tm_data}")

sonora_native_quality_test(tonematch)

# No heap call on the audio thread, with a model, without, and while a
# control thread swaps models; the parameter table is the contract's.
add_executable(test_native_tonematch_rt tests/test_rt.cpp)
target_link_libraries(test_native_tonematch_rt PRIVATE sonora_native_tonematch sonora_native_ampcab_nam
  sonora_native_tonematch_contract Threads::Threads)
target_compile_definitions(test_native_tonematch_rt PRIVATE SONORA_TONEMATCH_TEST_DATA="${_tm_data}")
add_test(NAME native_tonematch_rt COMMAND test_native_tonematch_rt)

# The session asset: import, sha check, NC propagation, the file slot.
add_executable(test_native_tonematch_assets tests/test_assets.cpp)
target_link_libraries(test_native_tonematch_assets PRIVATE sonora_native_tonematch sonora_native_tonematch_assets
  sonora_sha256 sonora_json)
target_compile_definitions(test_native_tonematch_assets PRIVATE SONORA_TONEMATCH_TEST_DATA="${_tm_data}")
add_test(NAME native_tonematch_assets COMMAND test_native_tonematch_assets)

# The LV2 and VST3 bundles, stereo and mono. The model is the "model" file
# slot (tonematch.h): the bundle driver's state scenario loads two of the
# suite's small test networks, named by their sha256 as a session asset is,
# and proves the slot through the audio. STATE_PARAMS: with no model and its
# defaults the processor is the input itself at 48 kHz, so the reset checks
# get a low shelf (+6 dB) and an output trim to see.
set(_tm_slot ${CMAKE_CURRENT_BINARY_DIR}/slot)
set(_tm_slot_files)
foreach(_net tiny mixed)
  file(SHA256 ${_tm_data}/${_net}.nam _sha)
  configure_file(${_tm_data}/${_net}.nam ${_tm_slot}/${_sha}.nam COPYONLY)
  list(APPEND _tm_slot_files ${_tm_slot}/${_sha}.nam)
endforeach()
# For the host's end-to-end Apply test (plugins/host/CMakeLists.txt).
set_property(GLOBAL PROPERTY SONORA_NATIVE_TONEMATCH_SLOT_FILES ${_tm_slot_files})
sonora_native_plugin(tonematch FACTORY make_tonematch DISPLAY "AS Tone Match" UID SNtm MONO_UID SMtm
  LV2_CATEGORY "lv2:SimulatorPlugin" VST3_CATEGORIES "Fx|Distortion" TELEMETRY FILES SLOT_ID model SLOT_KIND nam
  SLOT_FILES ${_tm_slot_files} STATE_PARAMS "5=6" "9=-6"
  LINK sonora_native_amp sonora_native_cab sonora_native_ampcab_nam sonora_native_tonematch_assets
       sonora_native_tonematch_contract sonora_native_ampcab_cards sonora_sha256)

# The Tone Match Drum contract (ADR-0325): drum feature families, kick and
# snare profiles and gates, the hit map and HitExtractor seam, the trainer
# arguments and the report, fakes and test. The subcommand's stub is picked
# by the app loop in ../CMakeLists.txt; its CLI test is here because the
# subcommand (tonematch-drum) and the file stem (tonematch_drum) differ.
target_sources(sonora_analyze PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_drum_json.cpp)
target_link_libraries(sonora_analyze PUBLIC sonora_native_tonematch_drum_contract)

add_executable(test_analyze_tonematch_drum_contract
  ${CMAKE_CURRENT_LIST_DIR}/../tests/test_tonematch_drum_contract.cpp)
target_link_libraries(test_analyze_tonematch_drum_contract PRIVATE sonora_analyze)
add_test(NAME analyze_tonematch_drum_contract COMMAND test_analyze_tonematch_drum_contract)
set_tests_properties(analyze_tonematch_drum_contract PROPERTIES LABELS analyze)

if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/../app/cmd_tonematch_drum.cpp")
  sonora_analyze_cli_test(analyze_cli_tonematch_drum_stub 1 "tonematch-drum: not implemented" tonematch-drum)
endif()

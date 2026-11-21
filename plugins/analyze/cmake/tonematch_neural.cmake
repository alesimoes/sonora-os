# The neural Tone Match contract (ADR-0323): trainer progress lines and the
# report, their fakes and test. The subcommand's stub is picked by the app
# loop in ../CMakeLists.txt; its CLI test is here because the subcommand
# (tonematch-neural) and the file stem (tonematch_neural) differ.
target_sources(sonora_analyze PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural_json.cpp)
target_link_libraries(sonora_analyze PUBLIC sonora_native_tonematch_contract)

add_executable(test_analyze_tonematch_neural_contract
  ${CMAKE_CURRENT_LIST_DIR}/../tests/test_tonematch_neural_contract.cpp)
target_link_libraries(test_analyze_tonematch_neural_contract PRIVATE sonora_analyze)
add_test(NAME analyze_tonematch_neural_contract COMMAND test_analyze_tonematch_neural_contract)
set_tests_properties(analyze_tonematch_neural_contract PROPERTIES LABELS analyze)

if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/../app/cmd_tonematch_neural.cpp")
  sonora_analyze_cli_test(analyze_cli_tonematch_neural_stub 1 "tonematch-neural: not implemented" tonematch-neural)
endif()

# The neural Tone Match (ADR-0323, ADR-0324): the contract (trainer progress
# lines and the report, their fakes and test) and the orchestration behind
# `sonora-analyze tonematch-neural`: case detection, isolation, capture
# alignment, the trainer as a child process, verification through the C++
# kernels, tiers, and the model in the session. The subcommand's stub is
# picked by the app loop in ../CMakeLists.txt; its CLI test is here because
# the subcommand (tonematch-neural) and the file stem (tonematch_neural)
# differ. Included from plugins/analyze/CMakeLists.txt.
target_sources(sonora_analyze PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural_json.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural/fit_files.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural/fit_verify.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural/isolation.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural/mode_detect.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural/model_run.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural/neural_fit.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural/pair_align.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural/session_assets.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural/tiers.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural/trainer_result.cpp)
# The pass's own headers, reachable by name, not part of the contract.
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_LIST_DIR}/../src/tonematch_neural)
target_link_libraries(sonora_analyze
  PUBLIC sonora_native_tonematch_contract
  PRIVATE sonora_native_ampcab_nam sonora_native_ampcab_cards sonora_sha256 sonora_stems)

# The command's second source: the trainer as a child process (fork, pipes,
# signals live in this one edge file, never in the library).
target_sources(sonora-analyze PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../app/trainer_posix.cpp)

add_executable(test_analyze_tonematch_neural_contract
  ${CMAKE_CURRENT_LIST_DIR}/../tests/test_tonematch_neural_contract.cpp)
target_link_libraries(test_analyze_tonematch_neural_contract PRIVATE sonora_analyze)
add_test(NAME analyze_tonematch_neural_contract COMMAND test_analyze_tonematch_neural_contract)
set_tests_properties(analyze_tonematch_neural_contract PROPERTIES LABELS analyze)

# One test per area, labelled `analyze`. No wall clock, no third-party audio,
# no network: the audio is synthetic, the models are the repository's own
# test networks, the trainer is a fake that obeys the protocol.
set(_tmn_nets "${CMAKE_CURRENT_LIST_DIR}/../../native/ampcab/tests/data")
function(sonora_tmn_test name source)
  add_executable(test_analyze_${name} ${CMAKE_CURRENT_LIST_DIR}/../tests/${source} ${ARGN})
  target_include_directories(test_analyze_${name} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../tests)
  target_link_libraries(test_analyze_${name} PRIVATE sonora_analyze sonora_audiofile sonora_json sonora_dsp
                        sonora_native_ampcab_nam sonora_sha256)
  target_compile_definitions(test_analyze_${name} PRIVATE TMN_NETS_DIR="${_tmn_nets}")
  add_test(NAME analyze_${name} COMMAND test_analyze_${name})
  set_tests_properties(analyze_${name} PROPERTIES LABELS analyze)
endfunction()

sonora_tmn_test(tonematch_neural_prep test_tonematch_neural_prep.cpp)
sonora_tmn_test(tonematch_neural_fit test_tonematch_neural_fit.cpp)
# The command's sources are compiled into its test (like test_tonematch_command):
# exit codes, the cancel flag and the real child-process runner run without
# a subprocess of our own.
sonora_tmn_test(tonematch_neural_command test_tonematch_neural_command.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../app/cmd_tonematch_neural.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../app/trainer_posix.cpp)
target_include_directories(test_analyze_tonematch_neural_command PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../app)
target_compile_definitions(test_analyze_tonematch_neural_command PRIVATE
  SONORA_TMN_QUICK_SEARCH_BUDGET=13
  FAKE_TRAINER="${CMAKE_CURRENT_LIST_DIR}/../tests/data/fake_trainer.sh"
  SONORA_TONE_DEFAULT_CAPTURES="${CMAKE_CURRENT_LIST_DIR}/../tests/data/tonematch_no_captures"
  SONORA_TONE_DEFAULT_CARDS="${CMAKE_CURRENT_LIST_DIR}/../../../brain/models")

if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/../app/cmd_tonematch_neural.cpp")
  sonora_analyze_cli_test(analyze_cli_tonematch_neural_stub 1 "tonematch-neural: not implemented" tonematch-neural)
else()
  # The binary's own messages with the exit code. `env`: a developer's
  # SONORA_TRAIN_SH must not turn "no trainer" into a run.
  function(sonora_tmn_cli_test name rc text)
    add_test(NAME ${name} COMMAND env SONORA_TRAIN_SH=/nonexistent/train.sh sh -c "${_sonora_analyze_expect}"
             $<TARGET_FILE:sonora-analyze> tonematch-neural ${ARGN})
    set_tests_properties(${name} PROPERTIES LABELS analyze ENVIRONMENT "EXPECT_RC=${rc};EXPECT_TEXT=${text}")
  endfunction()
  sonora_tmn_cli_test(analyze_cli_tonematch_neural_usage 2 "usage: sonora-analyze tonematch-neural")
  sonora_tmn_cli_test(analyze_cli_tonematch_neural_region 2 "the region must be 5 to 30 seconds"
    ref.wav --region 0:3 --di di.wav --session s)
  sonora_tmn_cli_test(analyze_cli_tonematch_neural_no_trainer 1 "is not installed here"
    ref.wav --region 0:10 --di di.wav --session s)
endif()

# A trainer that is missing or was never set up is reported with the step
# that fixes it (trainer_posix.h, kTrainerNotSetUp).
add_executable(test_analyze_trainer_setup ${CMAKE_CURRENT_LIST_DIR}/../tests/test_trainer_setup.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../app/trainer_posix.cpp)
target_include_directories(test_analyze_trainer_setup PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../app)
target_link_libraries(test_analyze_trainer_setup PRIVATE sonora_analyze)
add_test(NAME analyze_trainer_setup
         COMMAND test_analyze_trainer_setup ${CMAKE_CURRENT_LIST_DIR}/../tests/data/trainer_not_set_up.sh)
set_tests_properties(analyze_trainer_setup PROPERTIES LABELS analyze)

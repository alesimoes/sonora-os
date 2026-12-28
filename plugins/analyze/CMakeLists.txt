# sonora-analyze (ADR-0011 3.4, ADR-0046): offline analysis passes and the mix
# assistant's planner. Never on an audio thread; it allocates and reads files.
# Linux-only for now because it links common/model (the plan contract,
# ADR-0038), which is.
#
# This file is the single owner of the module's build (ADR-0066 §5). A pass
# adds its sources and tests in its own fragment, cmake/<pass>.cmake, which is
# included below when it exists; it never edits this file.

# time.pitch (ADR-0143 §6): its modules are new directories, and the files
# that would normally add them (the root, contracts/api, engine/control) are
# held by other features, so they hook in here. Each is optional. Tests under
# them are labelled "analyze" by the root as this directory's children; each
# module also sets its own label. The block moves to the root and
# engine/control once those files free.
foreach(_pitch_dir contracts/api/pitch common/pitch ui/pitch)
  if(EXISTS "${CMAKE_SOURCE_DIR}/${_pitch_dir}/CMakeLists.txt")
    add_subdirectory("${CMAKE_SOURCE_DIR}/${_pitch_dir}" "${CMAKE_BINARY_DIR}/${_pitch_dir}")
  endif()
endforeach()
# engine/pitch adds its sources to sonora_control, which engine/control
# defines later; so its fragment is read once the root has been, and only
# when that target exists (it does not in the neutral or plugins-only
# builds). include(), not add_subdirectory(): CMake refuses a subdirectory
# during deferred execution.
if(EXISTS "${CMAKE_SOURCE_DIR}/engine/pitch/pitch.cmake")
  if(CMAKE_VERSION VERSION_LESS 3.19)
    message(WARNING "engine/pitch needs CMake 3.19 (cmake_language DEFER); not built")
  else()
    function(_sonora_pitch_join_control)
      if(TARGET sonora_control)
        include("${CMAKE_SOURCE_DIR}/engine/pitch/pitch.cmake")
      endif()
    endfunction()
    cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _sonora_pitch_join_control)
  endif()
endif()

add_library(sonora_analyze STATIC
  src/mastering_plan.cpp
  src/mastering_rules.cpp
  src/mastering_rules_data.cpp
  src/master_planner.cpp
  src/mix_analysis.cpp
  src/reverb_measure.cpp)
target_include_directories(sonora_analyze PUBLIC include)
target_link_libraries(sonora_analyze PUBLIC sonora_model sonora_native_mastering sonora_json PRIVATE sonora_dsp)

# ONNX Runtime (ADR-0066 §2): only this module links it, only when asked, and a
# build without it is a full build (the classical passes are the default).
# cmake/models.cmake adds the runner source when SONORA_ONNX_FOUND.
option(SONORA_WITH_ONNX "Link ONNX Runtime into sonora-analyze for the model-backed passes" OFF)
set(SONORA_ONNX_FOUND FALSE)
if(SONORA_WITH_ONNX)
  find_library(SONORA_ONNX_LIBRARY onnxruntime)
  find_path(SONORA_ONNX_INCLUDE_DIR onnxruntime_cxx_api.h PATH_SUFFIXES onnxruntime onnxruntime/core/session)
  if(SONORA_ONNX_LIBRARY AND SONORA_ONNX_INCLUDE_DIR)
    set(SONORA_ONNX_FOUND TRUE)
  else()
    message(STATUS "sonora-analyze: ONNX Runtime not found; model-backed passes disabled")
  endif()
endif()

# The subcommands (app/commands.h): a pass's real command file replaces its
# stub by existing; fragments do not add app/cmd_*.cpp.
set(_sonora_analyze_app app/main.cpp)
foreach(_cmd key timbre tone vocal beat tonematch mixbalance tonematch_neural master vocalglue tonematch_drum separate models refx synctracks guitar_rebuild guitar_layer master2 measure compare role_profile finisher_learn drum_kit)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/app/cmd_${_cmd}.cpp")
    list(APPEND _sonora_analyze_app app/cmd_${_cmd}.cpp)
  else()
    list(APPEND _sonora_analyze_app app/cmd_${_cmd}_stub.cpp)
  endif()
endforeach()
add_executable(sonora-analyze ${_sonora_analyze_app} app/master2_codec.cpp)
target_link_libraries(sonora-analyze PRIVATE sonora_analyze sonora_audiofile sonora_json)

add_executable(test_analyze_mastering tests/test_mastering.cpp)
target_include_directories(test_analyze_mastering PRIVATE tests)
target_compile_definitions(test_analyze_mastering PRIVATE RULES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/mastering_rules.json")
target_link_libraries(test_analyze_mastering PRIVATE sonora_analyze sonora_dsp)
add_test(NAME analyze_mastering COMMAND test_analyze_mastering)

add_executable(test_analyze_mastering_rules_data tests/test_mastering_rules_data.cpp)
target_include_directories(test_analyze_mastering_rules_data PRIVATE tests)
target_compile_definitions(test_analyze_mastering_rules_data PRIVATE
  RULES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/mastering_rules.json"
  GOLDEN_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/mastering_suggestions.txt")
target_link_libraries(test_analyze_mastering_rules_data PRIVATE sonora_analyze sonora_dsp)
add_test(NAME analyze_mastering_rules_data COMMAND test_analyze_mastering_rules_data)

add_executable(test_analyze_reverb_measure tests/test_reverb_measure.cpp)
target_link_libraries(test_analyze_reverb_measure PRIVATE sonora_analyze)
add_test(NAME analyze_reverb_measure COMMAND test_analyze_reverb_measure)

add_executable(test_analyze_contract tests/test_analyze_contract.cpp)
target_link_libraries(test_analyze_contract PRIVATE sonora_analyze)
add_test(NAME analyze_contract COMMAND test_analyze_contract)

# The tone-match contract (ADR-0072): profile schema, staleness, fakes.
add_executable(test_analyze_tone_contract tests/test_tone_contract.cpp)
target_link_libraries(test_analyze_tone_contract PRIVATE sonora_analyze)
add_test(NAME analyze_tone_contract COMMAND test_analyze_tone_contract)
# The root labels no plugins/analyze test yet; this one carries its module's.
set_tests_properties(analyze_tone_contract PROPERTIES LABELS analyze)

# The beat contract (ADR-0114): report round trip, schema refusal, fake.
add_executable(test_analyze_beat_contract tests/test_beat_contract.cpp)
target_link_libraries(test_analyze_beat_contract PRIVATE sonora_analyze)
add_test(NAME analyze_beat_contract COMMAND test_analyze_beat_contract)
set_tests_properties(analyze_beat_contract PROPERTIES LABELS analyze)

# The tonematch contract (ADR-0309): feature set, proposal, report, fakes.
add_executable(test_analyze_tonematch_contract tests/test_tonematch_contract.cpp)
target_link_libraries(test_analyze_tonematch_contract PRIVATE sonora_analyze)
add_test(NAME analyze_tonematch_contract COMMAND test_analyze_tonematch_contract)
set_tests_properties(analyze_tonematch_contract PROPERTIES LABELS analyze)

# The mixbalance contract (ADR-0315): features, targets, proposal limits, report, fakes.
add_executable(test_analyze_mixbalance_contract tests/test_mixbalance_contract.cpp)
target_link_libraries(test_analyze_mixbalance_contract PRIVATE sonora_analyze)
add_test(NAME analyze_mixbalance_contract COMMAND test_analyze_mixbalance_contract)
set_tests_properties(analyze_mixbalance_contract PROPERTIES LABELS analyze)
# The master assistant contract (ADR-0318): target, diagnosis, report, cost, fakes.
add_executable(test_analyze_master_contract tests/test_master_contract.cpp)
target_link_libraries(test_analyze_master_contract PRIVATE sonora_analyze)
add_test(NAME analyze_master_contract COMMAND test_analyze_master_contract)
set_tests_properties(analyze_master_contract PROPERTIES LABELS analyze)
# The Vocal Glue contract (ADR-0312/0313): seat features, proposal, harmony
# spec, reports, fakes. The harmony seam takes common/pitch's PitchShifter.
add_executable(test_analyze_vocalglue_contract tests/test_vocalglue_contract.cpp)
target_link_libraries(test_analyze_vocalglue_contract PRIVATE sonora_analyze sonora_pitch)
add_test(NAME analyze_vocalglue_contract COMMAND test_analyze_vocalglue_contract)
set_tests_properties(analyze_vocalglue_contract PROPERTIES LABELS analyze)

# The command line: exit code and message together (ctest alone can check one
# or the other). `sh` is fine here: the module is Linux-only.
# No ';' in the script: CMake would read it as a list separator.
set(_sonora_analyze_expect [=[out=$("$0" "$@" 2>&1)
rc=$?
echo "rc=$rc $out"
[ "$rc" -eq "$EXPECT_RC" ] || exit 1
printf '%s' "$out" | grep -qF "$EXPECT_TEXT"]=])
function(sonora_analyze_cli_test name rc text)
  add_test(NAME ${name} COMMAND sh -c "${_sonora_analyze_expect}" $<TARGET_FILE:sonora-analyze> ${ARGN})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "EXPECT_RC=${rc};EXPECT_TEXT=${text}")
endfunction()
sonora_analyze_cli_test(analyze_cli_usage 2 "usage: sonora-analyze mastering" frobnicate)
sonora_analyze_cli_test(analyze_cli_mastering_usage 2 "usage: sonora-analyze mastering" mastering)
# Only while the stub is the one built; the pass's own tests replace these.
foreach(_cmd key timbre tone beat tonematch mixbalance master vocalglue)
  if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/app/cmd_${_cmd}.cpp")
    sonora_analyze_cli_test(analyze_cli_${_cmd}_stub 1 "${_cmd}: not implemented" ${_cmd})
  endif()
endforeach()

# Vocal Balance (ADR-0104): the subcommand is `vocal-balance`, the file is
# cmd_vocal. The usage line holds for the stub and for the real command.
sonora_analyze_cli_test(analyze_cli_vocal_usage 2 "usage: sonora-analyze vocal-balance" vocal-balance)

foreach(_fragment models key timbre tone vocal beat beat_tempo tonematch_neural tonematch master master2 vocalglue tonematch_drum separate mixbalance refx param_predictor render_batch finisher_tips measure finisher_learn synctracks guitar_rebuild guitar_layer drum_kit)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/${_fragment}.cmake")
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/${_fragment}.cmake")
  endif()
endforeach()

# The mastering rule table (ADR-0172) is data the CLI loads at start-up, with
# no built-in copy. The build tree keeps it next to the binary (data/); the
# install puts it at ../share/sonora/analyze/, both of which the CLI searches.
add_custom_command(TARGET sonora-analyze POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:sonora-analyze>/data
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/data/mastering_rules.json
          $<TARGET_FILE_DIR:sonora-analyze>/data/mastering_rules.json)
install(TARGETS sonora-analyze RUNTIME DESTINATION bin)
install(FILES data/mastering_rules.json DESTINATION share/sonora/analyze)

# A deleted or malformed table fails the CLI loudly (exit 1 with a message).
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/bad_rules/malformed.json" "{\"version\": 1, \"target_db\": [")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/bad_rules/missing_key.json" "{\"version\": 1}")
function(sonora_analyze_rules_cli_test name rules text)
  add_test(NAME ${name} COMMAND sh -c "${_sonora_analyze_expect}" $<TARGET_FILE:sonora-analyze> mastering nothing.wav)
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "EXPECT_RC=1;EXPECT_TEXT=${text};SONORA_ANALYZE_RULES=${rules}")
endfunction()
sonora_analyze_rules_cli_test(analyze_cli_rules_missing
  "${CMAKE_CURRENT_BINARY_DIR}/bad_rules/deleted.json" "mastering rules: cannot open")
sonora_analyze_rules_cli_test(analyze_cli_rules_malformed
  "${CMAKE_CURRENT_BINARY_DIR}/bad_rules/malformed.json" "mastering rules: not valid JSON")
sonora_analyze_rules_cli_test(analyze_cli_rules_incomplete
  "${CMAKE_CURRENT_BINARY_DIR}/bad_rules/missing_key.json" "mastering rules: missing")

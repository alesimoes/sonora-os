# Tone Match window (ai.tone_match_plugin, ADR-0309): the Qt-free half. The
# state machine behind every state of docs/design/tone-match.md, the runner
# that spawns `sonora-analyze tonematch` like ui/beat does, the chain cards
# and parameter cells, the reference probe and Apply as one Compound. The
# neural flow (ai.tone_match_neural, ADR-0323/0324, docs/design/
# tone-match-neural.md) sits beside it: modes, tiers, progress, the Tone tab's
# ten controls, the model library and Apply for a fitted model. The window
# itself (QML and its QObject) is in ui/qt, the only place Qt lives.
find_package(Threads REQUIRED)
add_library(sonora_ui_tone_match STATIC
  include/sonora/ui_tone_match/tone_match_view.h
  include/sonora/ui_tone_match/tone_match_meters.h
  include/sonora/ui_tone_match/tone_match_chain.h
  include/sonora/ui_tone_match/tone_match_model.h
  include/sonora/ui_tone_match/tone_match_runner.h
  include/sonora/ui_tone_match/tone_match_apply.h
  include/sonora/ui_tone_match/tone_match_fakes.h
  include/sonora/ui_tone_match/reference_probe.h
  include/sonora/ui_tone_match/runner_support.h
  include/sonora/ui_tone_match/neural_view.h
  include/sonora/ui_tone_match/neural_features.h
  include/sonora/ui_tone_match/neural_progress.h
  include/sonora/ui_tone_match/neural_runner.h
  include/sonora/ui_tone_match/neural_fakes.h
  include/sonora/ui_tone_match/neural_model.h
  include/sonora/ui_tone_match/neural_apply.h
  include/sonora/ui_tone_match/model_slot.h
  include/sonora/ui_tone_match/shared_shelf.h
  include/sonora/ui_tone_match/slot_picker.h
  include/sonora/ui_tone_match/missing_models.h
  include/sonora/ui_tone_match/tone_params.h
  include/sonora/ui_tone_match/drum_view.h
  include/sonora/ui_tone_match/drum_runner.h
  include/sonora/ui_tone_match/drum_meters.h
  include/sonora/ui_tone_match/drum_chain.h
  include/sonora/ui_tone_match/drum_model.h
  include/sonora/ui_tone_match/drum_fakes.h
  include/sonora/ui_tone_match/tone_library.h
  src/runner_support.cpp
  src/neural_features.cpp
  src/neural_progress.cpp
  src/neural_runner.cpp
  src/neural_model.cpp
  src/neural_view_build.cpp
  src/neural_apply.cpp
  src/model_slot.cpp
  src/shared_shelf.cpp
  src/slot_picker.cpp
  src/missing_models.cpp
  src/tone_params.cpp
  src/drum_runner.cpp
  src/drum_meters.cpp
  src/drum_chain.cpp
  src/drum_model.cpp
  src/tone_library.cpp
  src/tone_match_view.cpp
  src/tone_match_meters.cpp
  src/tone_match_chain.cpp
  src/tone_match_model.cpp
  src/tone_match_runner.cpp
  src/tone_match_apply.cpp
  src/reference_probe.cpp)
target_include_directories(sonora_ui_tone_match PUBLIC include)
target_link_libraries(sonora_ui_tone_match PUBLIC sonora_analyze sonora_model sonora_platform sonora_audiofile
  sonora_native_tonematch_contract sonora_native_ampcab_library sonora_json sonora_sha256 Threads::Threads)
target_compile_features(sonora_ui_tone_match PUBLIC cxx_std_17)

foreach(_t states parts runner neural_features neural_states neural_modes neural_runner tone_library tone_apply model_slot shared_shelf slot_picker missing_models drum_model drum_runner)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_tone_match_${_t}.cpp)
    set(_src tests/test_tone_match_${_t}.cpp)
  else()
    set(_src tests/test_${_t}.cpp)
  endif()
  add_executable(test_ui_tone_match_${_t} ${_src})
  target_link_libraries(test_ui_tone_match_${_t} PRIVATE sonora_ui_tone_match)
  add_test(NAME ui_tone_match_${_t} COMMAND test_ui_tone_match_${_t})
  set_tests_properties(ui_tone_match_${_t} PROPERTIES LABELS ui)
endforeach()
# The suite's small test networks, as files to import.
foreach(_t shared_shelf slot_picker missing_models)
  target_compile_definitions(test_ui_tone_match_${_t} PRIVATE
    SONORA_SHELF_TEST_DATA="${CMAKE_SOURCE_DIR}/plugins/native/ampcab/tests/data")
endforeach()

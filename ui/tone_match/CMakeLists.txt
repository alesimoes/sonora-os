# Tone Match windows (ai.tone_match_plugin, ADR-0309; ai.tone_match_drums_neural,
# ADR-0325): the Qt-free half. The state machines behind every state of
# docs/design/tone-match.md and docs/design/tone-match-drum.md, the runners
# that spawn `sonora-analyze tonematch` and `tonematch-drum` like ui/beat does,
# the chain cards and parameter cells, the reference probe and Apply as one
# Compound. The windows themselves (QML and their QObjects) are in ui/qt, the
# only place Qt lives.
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
  include/sonora/ui_tone_match/reference_region.h
  include/sonora/ui_tone_match/drum_view.h
  include/sonora/ui_tone_match/drum_model.h
  include/sonora/ui_tone_match/drum_report_rows.h
  include/sonora/ui_tone_match/drum_stages.h
  include/sonora/ui_tone_match/drum_runner.h
  include/sonora/ui_tone_match/drum_apply.h
  include/sonora/ui_tone_match/drum_fakes.h
  include/sonora/ui_tone_match/drum_hits.h
  src/tone_match_view.cpp
  src/tone_match_meters.cpp
  src/tone_match_chain.cpp
  src/tone_match_model.cpp
  src/tone_match_runner.cpp
  src/tone_match_apply.cpp
  src/reference_probe.cpp
  src/reference_region.cpp
  src/drum_model.cpp
  src/drum_model_view.cpp
  src/drum_report_rows.cpp
  src/drum_stages.cpp
  src/drum_runner.cpp
  src/drum_apply.cpp
  src/drum_hits.cpp)
target_include_directories(sonora_ui_tone_match PUBLIC include)
target_link_libraries(sonora_ui_tone_match PUBLIC sonora_analyze sonora_native_tonematch_drum_contract sonora_model
  sonora_platform sonora_audiofile Threads::Threads)
target_compile_features(sonora_ui_tone_match PUBLIC cxx_std_17)

foreach(_t states parts runner drum_states drum_parts drum_runner)
  add_executable(test_ui_tone_match_${_t} tests/test_tone_match_${_t}.cpp)
  target_link_libraries(test_ui_tone_match_${_t} PRIVATE sonora_ui_tone_match)
  add_test(NAME ui_tone_match_${_t} COMMAND test_ui_tone_match_${_t})
  set_tests_properties(ui_tone_match_${_t} PROPERTIES LABELS ui)
endforeach()

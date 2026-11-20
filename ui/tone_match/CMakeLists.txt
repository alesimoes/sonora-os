# Tone Match window (ai.tone_match_plugin, ADR-0309): the Qt-free half. The
# state machine behind every state of docs/design/tone-match.md, the runner
# that spawns `sonora-analyze tonematch` like ui/beat does, the chain cards
# and parameter cells, the reference probe and Apply as one Compound. The
# window itself (QML and its QObject) is in ui/qt, the only place Qt lives.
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
  src/tone_match_view.cpp
  src/tone_match_meters.cpp
  src/tone_match_chain.cpp
  src/tone_match_model.cpp
  src/tone_match_runner.cpp
  src/tone_match_apply.cpp
  src/reference_probe.cpp)
target_include_directories(sonora_ui_tone_match PUBLIC include)
target_link_libraries(sonora_ui_tone_match PUBLIC sonora_analyze sonora_model sonora_platform sonora_audiofile
  Threads::Threads)
target_compile_features(sonora_ui_tone_match PUBLIC cxx_std_17)

foreach(_t states parts runner)
  add_executable(test_ui_tone_match_${_t} tests/test_tone_match_${_t}.cpp)
  target_link_libraries(test_ui_tone_match_${_t} PRIVATE sonora_ui_tone_match)
  add_test(NAME ui_tone_match_${_t} COMMAND test_ui_tone_match_${_t})
  set_tests_properties(ui_tone_match_${_t} PROPERTIES LABELS ui)
endforeach()

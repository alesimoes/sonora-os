# Vocal Glue window (ai.vocal_glue, ADR-0312/0313): the Qt-free half. The state
# machines behind every state of docs/design/vocal-glue-window.md (Harmony and
# Seat), the runner that spawns `sonora-analyze vocalglue` like ui/tone_match
# does, and Apply as one Compound. Tone Match's meter, cell and reference types
# are reused. The window itself (QML and its QObject) is in ui/qt, the only
# place Qt lives.
find_package(Threads REQUIRED)
add_library(sonora_ui_vocal_glue STATIC
  include/sonora/ui_vocal_glue/vocal_glue_view.h
  include/sonora/ui_vocal_glue/vocal_glue_job.h
  include/sonora/ui_vocal_glue/vocal_glue_fakes.h
  include/sonora/ui_vocal_glue/harmony_model.h
  include/sonora/ui_vocal_glue/seat_blocks.h
  include/sonora/ui_vocal_glue/seat_features_view.h
  include/sonora/ui_vocal_glue/seat_model.h
  include/sonora/ui_vocal_glue/seat_apply.h
  src/vocal_glue_job.cpp
  src/vocal_glue_runner.cpp
  src/harmony_model.cpp
  src/seat_blocks.cpp
  src/seat_features_view.cpp
  src/seat_model.cpp
  src/seat_apply.cpp)
target_include_directories(sonora_ui_vocal_glue PUBLIC include)
target_link_libraries(sonora_ui_vocal_glue PUBLIC sonora_ui_tone_match sonora_analyze sonora_model sonora_platform
  Threads::Threads)
target_compile_features(sonora_ui_vocal_glue PUBLIC cxx_std_17)

foreach(_t harmony seat job apply)
  add_executable(test_ui_vocal_glue_${_t} tests/test_vocal_glue_${_t}.cpp)
  target_link_libraries(test_ui_vocal_glue_${_t} PRIVATE sonora_ui_vocal_glue)
  add_test(NAME ui_vocal_glue_${_t} COMMAND test_ui_vocal_glue_${_t})
  set_tests_properties(ui_vocal_glue_${_t} PROPERTIES LABELS ui)
endforeach()

# Guitar Rebuild window (ADR-0379, docs/design/guitar-rebuild.md): the Qt-free
# half. The state machine behind every state of the spec, its words in English
# and Portuguese, the result rows, the analysis seam (an interface and a fake)
# and Apply as the members of one mix.plan.apply. The window itself (QML and
# its QObject) is in ui/qt, the only place Qt lives.
add_library(sonora_ui_guitar_rebuild STATIC
  include/sonora/ui_guitar_rebuild/rebuild_text.h
  include/sonora/ui_guitar_rebuild/rebuild_view.h
  include/sonora/ui_guitar_rebuild/rebuild_verdict.h
  include/sonora/ui_guitar_rebuild/rebuild_rows.h
  include/sonora/ui_guitar_rebuild/rebuild_runner.h
  include/sonora/ui_guitar_rebuild/rebuild_process_runner.h
  include/sonora/ui_guitar_rebuild/rebuild_fakes.h
  include/sonora/ui_guitar_rebuild/rebuild_model.h
  include/sonora/ui_guitar_rebuild/rebuild_apply.h
  src/rebuild_text.cpp
  src/rebuild_verdict.cpp
  src/rebuild_rows.cpp
  src/rebuild_model.cpp
  src/rebuild_model_view.cpp
  src/rebuild_apply.cpp
  src/rebuild_process_runner.cpp)
target_include_directories(sonora_ui_guitar_rebuild PUBLIC include)
target_link_libraries(sonora_ui_guitar_rebuild PUBLIC sonora_ui_tone_match sonora_model sonora_api
  sonora_platform)
target_compile_features(sonora_ui_guitar_rebuild PUBLIC cxx_std_17)

foreach(_t states rows apply runner)
  add_executable(test_ui_guitar_rebuild_${_t} tests/test_rebuild_${_t}.cpp)
  target_link_libraries(test_ui_guitar_rebuild_${_t} PRIVATE sonora_ui_guitar_rebuild sonora_api_fake)
  add_test(NAME ui_guitar_rebuild_${_t} COMMAND test_ui_guitar_rebuild_${_t})
  set_tests_properties(ui_guitar_rebuild_${_t} PROPERTIES LABELS ui)
endforeach()

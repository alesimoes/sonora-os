# Mix Balance window (ai.mix_balance, ADR-0315): the Qt-free half. The state
# machine behind every state of docs/design/mix-balance-window.md, the report
# rows, the parameter cells, the runner that spawns `sonora-analyze mixbalance`
# like ui/tone_match does, and Apply as one Compound per scope. The window
# itself (QML and its QObject) is in ui/qt, the only place Qt lives.
find_package(Threads REQUIRED)
add_library(sonora_ui_mix_balance STATIC
  include/sonora/ui_mix_balance/mix_balance_view.h
  include/sonora/ui_mix_balance/mix_balance_cells.h
  include/sonora/ui_mix_balance/mix_balance_rows.h
  include/sonora/ui_mix_balance/mix_balance_runner.h
  include/sonora/ui_mix_balance/mix_balance_apply.h
  include/sonora/ui_mix_balance/mix_balance_levels.h
  include/sonora/ui_mix_balance/mix_balance_model.h
  include/sonora/ui_mix_balance/mix_balance_targets.h
  include/sonora/ui_mix_balance/mix_balance_bounce.h
  src/mix_balance_view.cpp
  src/mix_balance_cells.cpp
  src/mix_balance_rows.cpp
  src/mix_balance_runner.cpp
  src/mix_balance_apply.cpp
  src/mix_balance_levels.cpp
  src/mix_balance_targets.cpp
  src/mix_balance_model.cpp
  src/mix_balance_model_view.cpp
  src/mix_balance_bounce.cpp)
target_include_directories(sonora_ui_mix_balance PUBLIC include)
target_link_libraries(sonora_ui_mix_balance PUBLIC sonora_ui_tone_match sonora_analyze sonora_model sonora_platform
  sonora_api Threads::Threads)
target_compile_features(sonora_ui_mix_balance PUBLIC cxx_std_17)

# bounce: the pre-fader renders on the engine's offline bounce (ADR-0315).
foreach(_t states levels parts runner bounce)
  add_executable(test_ui_mix_balance_${_t} tests/test_mix_balance_${_t}.cpp)
  target_link_libraries(test_ui_mix_balance_${_t} PRIVATE sonora_ui_mix_balance)
  add_test(NAME ui_mix_balance_${_t} COMMAND test_ui_mix_balance_${_t})
  set_tests_properties(ui_mix_balance_${_t} PROPERTIES LABELS ui)
endforeach()

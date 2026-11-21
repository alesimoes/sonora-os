# Master Assistant window (ai.master, ADR-0318): the Qt-free half. The state
# machine behind every state of docs/design/master-assistant-window.md, the
# runner that spawns `sonora-analyze master` like ui/tone_match does, the
# rows and cards the report becomes, Apply as one Compound through the
# MasterAssistantPlanner, and the Bounce window's loudness ownership rule. The
# window itself (QML and its QObject) is in ui/qt, the only place Qt lives.
find_package(Threads REQUIRED)
add_library(sonora_ui_master_assistant STATIC
  include/sonora/ui_master_assistant/master_view.h
  include/sonora/ui_master_assistant/master_format.h
  include/sonora/ui_master_assistant/master_model.h
  include/sonora/ui_master_assistant/master_runner.h
  include/sonora/ui_master_assistant/master_apply.h
  include/sonora/ui_master_assistant/bounce_loudness.h
  include/sonora/ui_master_assistant/master_assistant_fakes.h
  src/master_format.cpp
  src/master_cost.cpp
  src/master_cards.cpp
  src/master_fix.cpp
  src/master_model.cpp
  src/master_view.cpp
  src/master_runner.cpp
  src/master_apply.cpp
  src/bounce_loudness.cpp)
target_include_directories(sonora_ui_master_assistant PUBLIC include)
target_link_libraries(sonora_ui_master_assistant PUBLIC sonora_ui_tone_match sonora_analyze sonora_model
  sonora_platform Threads::Threads)
target_compile_features(sonora_ui_master_assistant PUBLIC cxx_std_17)

foreach(_t states parts runner)
  add_executable(test_ui_master_assistant_${_t} tests/test_master_assistant_${_t}.cpp)
  target_link_libraries(test_ui_master_assistant_${_t} PRIVATE sonora_ui_master_assistant)
  add_test(NAME ui_master_assistant_${_t} COMMAND test_ui_master_assistant_${_t})
  set_tests_properties(ui_master_assistant_${_t} PROPERTIES LABELS ui)
endforeach()

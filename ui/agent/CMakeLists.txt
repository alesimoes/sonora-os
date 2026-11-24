# Mix agent panel (ai.agent_protocol, slice U1; ADR-0337/0338/0341): the
# Qt-free half. What the operator sees of an agent job, from the AgentState
# and AgentAudit events and the reply to agent.diff, and the operator's own
# commands (approve, reject, stop). The window is in ui/qt. Depends on the
# contract only; tests drive it against api::testing::FakeAgentSession.
add_library(sonora_ui_agent STATIC
  include/sonora/ui_agent/agent_view.h
  include/sonora/ui_agent/agent_text.h
  include/sonora/ui_agent/agent_panel_model.h
  src/agent_text.cpp
  src/agent_panel_model.cpp
  src/agent_panel_view.cpp)
target_include_directories(sonora_ui_agent PUBLIC include)
target_link_libraries(sonora_ui_agent PUBLIC sonora_api)
target_compile_features(sonora_ui_agent PUBLIC cxx_std_17)

add_executable(test_ui_agent_panel tests/test_agent_panel.cpp)
target_link_libraries(test_ui_agent_panel PRIVATE sonora_ui_agent sonora_api_fake sonora_model)
add_test(NAME ui_agent_panel COMMAND test_ui_agent_panel)
set_tests_properties(ui_agent_panel PROPERTIES LABELS ui)

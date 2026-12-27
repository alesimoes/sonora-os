# The Mix Agent panel (ai.agent_protocol U1): the controller over ui/agent
# (Qt-free: the state machine and every string), its QML and its test, hooked
# in here so the shared lists stay untouched. Included at the end of
# CMakeLists.txt.
if(NOT TARGET sonora_ui_agent)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/agent ${CMAKE_BINARY_DIR}/ui/agent)
endif()
# ADR-0380 U2: the agent's relayed view, window and tool commands (Qt-free).
add_library(sonora_ui_agent_relay STATIC src/agent_ui_relay.h src/agent_ui_relay.cpp)
target_include_directories(sonora_ui_agent_relay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(sonora_ui_agent_relay PUBLIC sonora_api)
add_executable(test_ui_agent_ui_relay tests/test_agent_ui_relay.cpp)
target_link_libraries(test_ui_agent_ui_relay PRIVATE sonora_ui_agent_relay)
add_test(NAME ui_agent_ui_relay COMMAND test_ui_agent_ui_relay)

sonora_ui_library(sonora_ui_agent_qt QT SOURCES
  src/agent_panel_controller.h src/agent_panel_controller.cpp qml/AgentWindow.qml
  qml/AgentWaitingPill.qml)
set_source_files_properties(qml/AgentWindow.qml qml/AgentWaitingPill.qml PROPERTIES HEADER_FILE_ONLY ON)
target_link_libraries(sonora_ui_agent_qt PUBLIC sonora_ui_agent sonora_ui_core sonora_ui_agent_relay)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_agent_qt)
qt_add_resources(sonora_ui_qml sonora_qml_agent PREFIX /sonora FILES qml/AgentWindow.qml
  qml/AgentWaitingPill.qml)

# The controller over the fake agent session and the window's QML: the
# controller's replies and events, and what the window shows of them.
add_executable(test_ui_agent_window tests/test_agent_window.cpp)
target_link_libraries(test_ui_agent_window PRIVATE sonora_ui_qt sonora_api_fake sonora_model)
add_test(NAME ui_agent_window COMMAND test_ui_agent_window)
set_tests_properties(ui_agent_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

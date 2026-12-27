# Master Assistant window (ai.master, ADR-0318): the controller over
# ui/master_assistant (Qt-free: the state machine, the analyzer runner, Apply as
# one Compound, the Bounce loudness rule), its QML in the list in
# CMakeLists.txt, and its test. Linux only: the runner spawns sonora-analyze
# through the POSIX child-process seam, as ui/tone_match does. Included after
# tone_match.cmake, whose view-map functions the parameter cells reuse.
if(NOT SONORA_PLATFORM STREQUAL "linux")
  return()
endif()
if(NOT TARGET sonora_ui_tone_match)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/tone_match ${CMAKE_BINARY_DIR}/ui/tone_match)
endif()
if(NOT TARGET sonora_ui_master_assistant)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/master_assistant ${CMAKE_BINARY_DIR}/ui/master_assistant)
endif()
sonora_ui_library(sonora_ui_masterassistant QT SOURCES
  src/master_assistant_controller.h src/master_assistant_controller.cpp
  src/master_assistant_view_map.h src/master_assistant_view_map.cpp)
target_link_libraries(sonora_ui_masterassistant PUBLIC sonora_ui_master_assistant sonora_ui_tonematch
  sonora_ui_inserts)
target_compile_definitions(sonora_ui_masterassistant PUBLIC SONORA_UI_MASTER_ASSISTANT=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_masterassistant)

# The controller over a real insert chain and a scripted analyzer: a file to
# Apply on the Master, Apply as one undo step, the refusal, the loudness rule,
# and the windows' QML.
add_executable(test_ui_master_assistant tests/test_master_assistant.cpp)
target_link_libraries(test_ui_master_assistant PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_master_assistant COMMAND test_ui_master_assistant)
set_tests_properties(ui_master_assistant PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

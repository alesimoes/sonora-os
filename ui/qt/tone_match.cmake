# Tone Match windows (ai.tone_match_plugin, ADR-0309; the kick and snare window,
# ADR-0325): the controllers over ui/tone_match (Qt-free: the state machines,
# the analyzer runners, Apply), their QML in the list in CMakeLists.txt, and
# their tests. Linux only: the runners spawn sonora-analyze through the POSIX
# child-process seam, as ui/beat does. Included at the end of CMakeLists.txt.
if(NOT SONORA_PLATFORM STREQUAL "linux")
  return()
endif()
if(NOT TARGET sonora_ui_tone_match)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/tone_match ${CMAKE_BINARY_DIR}/ui/tone_match)
endif()
sonora_ui_library(sonora_ui_tonematch QT SOURCES
  src/tone_match_controller.h src/tone_match_controller.cpp
  src/tone_match_view_map.h src/tone_match_view_map.cpp
  src/tone_match_drum_controller.h src/tone_match_drum_controller.cpp
  src/tone_match_drum_view_map.h src/tone_match_drum_view_map.cpp
  src/tone_match_drum_source.h src/tone_match_drum_source.cpp)
target_link_libraries(sonora_ui_tonematch PUBLIC sonora_ui_tone_match sonora_ui_inserts sonora_ui_edit
  sonora_ui_session)
target_compile_definitions(sonora_ui_tonematch PUBLIC SONORA_UI_TONE_MATCH=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_tonematch)

# The controllers over a real insert chain and a scripted analyzer: a file to
# Apply, Apply as one undo step, the refusals, and the windows' QML.
foreach(_t tone_match tone_match_drum)
  add_executable(test_ui_${_t} tests/test_${_t}.cpp)
  target_link_libraries(test_ui_${_t} PRIVATE sonora_ui_qt)
  add_test(NAME ui_${_t} COMMAND test_ui_${_t})
  set_tests_properties(ui_${_t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                       FAIL_REGULAR_EXPRESSION "Binding loop")
endforeach()

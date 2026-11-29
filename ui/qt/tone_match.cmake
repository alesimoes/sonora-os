# Tone Match window (ai.tone_match_plugin, ADR-0309): the controller over
# ui/tone_match (Qt-free: the state machine, the analyzer runner, Apply), its
# QML in the list in CMakeLists.txt, and its test. Linux only: the runner
# spawns sonora-analyze through the POSIX child-process seam, as ui/beat does.
# Included at the end of CMakeLists.txt.
if(NOT SONORA_PLATFORM STREQUAL "linux")
  return()
endif()
if(NOT TARGET sonora_ui_tone_match)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/tone_match ${CMAKE_BINARY_DIR}/ui/tone_match)
endif()
sonora_ui_library(sonora_ui_tonematch QT SOURCES
  src/tone_match_controller.h src/tone_match_controller.cpp
  src/tone_match_view_map.h src/tone_match_view_map.cpp
  src/tone_match_resolver.h
  src/tone_match_neural_controller.h src/tone_match_neural_controller.cpp
  src/tone_match_neural_map.h src/tone_match_neural_map.cpp
  src/tone_shelf_controller.h src/tone_shelf_controller.cpp
  src/tone_slot_picker_controller.h src/tone_slot_picker_controller.cpp
  src/missing_models_controller.h src/missing_models_controller.cpp
  src/tone_match_drum_controller.h src/tone_match_drum_controller.cpp
  src/tone_match_drum_map.h src/tone_match_drum_map.cpp)
target_link_libraries(sonora_ui_tonematch PUBLIC sonora_ui_tone_match sonora_ui_inserts sonora_session_files)
target_compile_definitions(sonora_ui_tonematch PUBLIC SONORA_UI_TONE_MATCH=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_tonematch)
# The picker's and the missing-model dialog's wiring (tone_slots_hookup.h):
# the application's, since it names the shell and the session.
target_sources(sonora-ui PRIVATE src/tone_slots_hookup.h src/tone_slots_hookup.cpp)

# The controller over a real insert chain and a scripted analyzer: a file to
# Apply, Apply as one undo step, the refusals, and the window's QML.
add_executable(test_ui_tone_match tests/test_tone_match.cpp)
target_link_libraries(test_ui_tone_match PRIVATE sonora_ui_qt)
add_test(NAME ui_tone_match COMMAND test_ui_tone_match)
set_tests_properties(ui_tone_match PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# The neural flow on the same rig: a scripted trainer and real session
# folders: a reference to Apply as one undo step, Cancel and the refusals
# (neural), the library and the window's tabs (neural_library); the drum flow
# (drum): Kick and Snare in the class row, the run, the hit strips and Apply;
# the shared tone library section of the Library tab (shelf); the library
# picker of an amp or cabinet panel and the missing-model dialog (slots).
foreach(_t neural neural_library shelf slots drum)
  add_executable(test_ui_tone_match_${_t} tests/test_tone_match_${_t}.cpp)
  target_link_libraries(test_ui_tone_match_${_t} PRIVATE sonora_ui_qt)
  add_test(NAME ui_tone_match_${_t} COMMAND test_ui_tone_match_${_t})
  set_tests_properties(ui_tone_match_${_t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                       FAIL_REGULAR_EXPRESSION "Binding loop")
endforeach()
# The suite's small test networks, as files to import.
foreach(_t shelf slots)
  target_compile_definitions(test_ui_tone_match_${_t} PRIVATE
    SONORA_SHELF_TEST_DATA="${CMAKE_SOURCE_DIR}/plugins/native/ampcab/tests/data")
endforeach()

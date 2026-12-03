# Sync Tracks window (edit.sync_tracks, ADR-0353): the controller over
# ui/sync_tracks (Qt-free: the analyser runner, the planner, the preview rows),
# its QML in the list in CMakeLists.txt, and its test. Linux only: the runner
# spawns sonora-analyze through the POSIX child-process seam, as ui/vocal_glue
# does. Included at the end of CMakeLists.txt.
if(NOT SONORA_PLATFORM STREQUAL "linux")
  return()
endif()
if(NOT TARGET sonora_ui_sync_tracks)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/sync_tracks ${CMAKE_BINARY_DIR}/ui/sync_tracks)
endif()
sonora_ui_library(sonora_ui_synctracks QT SOURCES
  src/sync_tracks_controller.h src/sync_tracks_controller.cpp
  src/sync_drums_controller.h src/sync_drums_controller.cpp
  src/sync_wizard.h src/sync_wizard.cpp)
target_link_libraries(sonora_ui_synctracks PUBLIC sonora_ui_sync_tracks sonora_ui_edit)
target_compile_definitions(sonora_ui_synctracks PUBLIC SONORA_UI_SYNC_TRACKS=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_synctracks)

# The controller over a real document and a scripted analyser: Analyse to
# Preview rows, Apply as one undo step "Sync Tracks" that Undo restores, low
# confidence shown and untouched, the stale refusal after an edit, Cancel,
# and the window's QML.
add_executable(test_ui_sync_tracks_window tests/test_sync_tracks.cpp)
target_link_libraries(test_ui_sync_tracks_window PRIVATE sonora_ui_qt)
add_test(NAME ui_sync_tracks_window COMMAND test_ui_sync_tracks_window)
set_tests_properties(ui_sync_tracks_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# Phase 2, Align drums (design 18.4, 18.8): off by default, the kit list
# confirmed before anything is applied, the tempo map as its own step and
# Restore giving back the old map exactly, a run-over click locating, and
# the drums panel's QML.
add_executable(test_ui_sync_tracks_drums_window tests/test_sync_drums.cpp)
target_link_libraries(test_ui_sync_tracks_drums_window PRIVATE sonora_ui_qt)
add_test(NAME ui_sync_tracks_drums_window COMMAND test_ui_sync_tracks_drums_window)
set_tests_properties(ui_sync_tracks_drums_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# The window's frame: no wheel, press or middle drag reaches the Edit window
# under it; it moves by its title and resizes by its edges, clamped, and the
# drums panel shares the room; the size holds across a close and reopen.
add_executable(test_ui_sync_tracks_frame tests/test_sync_tracks_frame.cpp)
target_link_libraries(test_ui_sync_tracks_frame PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_sync_tracks_frame COMMAND test_ui_sync_tracks_frame)
set_tests_properties(ui_sync_tracks_frame PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# The window's steps (SyncWizard): Setup, Drums, Review, Done; "Confirm and
# analyse" running the second analysis on the confirmed kit; a setting
# changed after the analysis dropping its results; Apply only in Review.
add_executable(test_ui_sync_tracks_wizard tests/test_sync_wizard.cpp)
target_link_libraries(test_ui_sync_tracks_wizard PRIVATE sonora_ui_qt)
add_test(NAME ui_sync_tracks_wizard COMMAND test_ui_sync_tracks_wizard)
set_tests_properties(ui_sync_tracks_wizard PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

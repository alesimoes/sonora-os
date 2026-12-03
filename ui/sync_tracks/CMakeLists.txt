# Sync Tracks window (ADR-0353): the Qt-free half. The runner that spawns
# `sonora-analyze sync-tracks` like ui/vocal_glue does, the planner that
# turns the report into one Compound of SetPlaylistRegions, and the preview
# rows. The window (QML and its QObject) is in ui/qt, the only place Qt lives.
find_package(Threads REQUIRED)
add_library(sonora_ui_sync_tracks STATIC
  include/sonora/ui_sync_tracks/sync_drums.h
  include/sonora/ui_sync_tracks/sync_job.h
  include/sonora/ui_sync_tracks/sync_plan.h
  include/sonora/ui_sync_tracks/sync_preview.h
  src/sync_drums.cpp
  src/sync_job.cpp
  src/sync_pieces.h
  src/sync_pieces.cpp
  src/sync_plan.cpp
  src/sync_preview.cpp)
target_include_directories(sonora_ui_sync_tracks PUBLIC include)
target_link_libraries(sonora_ui_sync_tracks PUBLIC sonora_analyze sonora_model sonora_platform Threads::Threads)
target_compile_features(sonora_ui_sync_tracks PUBLIC cxx_std_17)

foreach(_t plan regions joins job drums)
  add_executable(test_ui_sync_tracks_${_t} tests/test_sync_${_t}.cpp)
  target_include_directories(test_ui_sync_tracks_${_t} PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
  target_link_libraries(test_ui_sync_tracks_${_t} PRIVATE sonora_ui_sync_tracks)
  add_test(NAME ui_sync_tracks_${_t} COMMAND test_ui_sync_tracks_${_t})
  set_tests_properties(ui_sync_tracks_${_t} PROPERTIES LABELS ui)
endforeach()

# End to end through the real child process (ADR-0353): a session and its
# WAV files written by the test, `sonora-analyze sync-tracks`, the strict
# report reader, the planner, apply and undo. Here and not in plugins/analyze
# because the planner is this module's, and analyze must not depend on ui.
add_executable(test_analyze_synctracks_e2e tests/test_sync_e2e.cpp)
target_include_directories(test_analyze_synctracks_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/common/model/tests ${CMAKE_SOURCE_DIR}/plugins/analyze/tests)
target_link_libraries(test_analyze_synctracks_e2e PRIVATE sonora_ui_sync_tracks sonora_audiofile)
target_compile_definitions(test_analyze_synctracks_e2e PRIVATE SONORA_ANALYZE_EXE="$<TARGET_FILE:sonora-analyze>")
add_dependencies(test_analyze_synctracks_e2e sonora-analyze)
add_test(NAME analyze_synctracks_e2e COMMAND test_analyze_synctracks_e2e)
set_tests_properties(analyze_synctracks_e2e PROPERTIES LABELS "analyze;ui")

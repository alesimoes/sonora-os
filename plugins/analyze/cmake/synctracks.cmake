# Sync Tracks (ADR-0353): the report contract, the analysis and the tests.
# app/cmd_synctracks.cpp is the subcommand (`sync-tracks`). The session is
# rendered through the vocalglue pass's bed renderer (vocalglue.cmake).
target_sources(sonora_analyze PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/sync_report.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/onsets.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/offsets.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/joins.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/sync_pipeline.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/units.cpp)

add_executable(test_analyze_synctracks_analysis tests/test_synctracks_analysis.cpp)
target_include_directories(test_analyze_synctracks_analysis PRIVATE tests)
target_link_libraries(test_analyze_synctracks_analysis PRIVATE sonora_analyze sonora_dsp)
add_test(NAME analyze_synctracks_analysis COMMAND test_analyze_synctracks_analysis)
set_tests_properties(analyze_synctracks_analysis PROPERTIES LABELS analyze)

sonora_analyze_cli_test(analyze_cli_synctracks_usage 2 "usage: sonora-analyze sync-tracks" sync-tracks)
sonora_analyze_cli_test(analyze_cli_synctracks_missing 1 "sonora-analyze:" sync-tracks --session /nonexistent-sync-session)

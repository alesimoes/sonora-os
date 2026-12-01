# Sync Tracks (ADR-0353): the report contract (schema 1) and its reader and
# writer. The analysis and the `sync-tracks` subcommand join this fragment.
target_sources(sonora_analyze PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/synctracks/sync_report.cpp)

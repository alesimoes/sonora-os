# A session folder on disk (ADR-0015 §3, §6; ADR-0007 update of
# 2026-10-25). Layer 2: the model's bytes, the platform's syncs. The
# engine's saver thread links it; the interface's tests link it to stand in
# for the engine, and the interface itself does not. Never on the audio
# thread.
add_library(sonora_session_files STATIC src/session_folder.cpp src/session_import.cpp
            src/session_import_plan_ops.cpp src/session_import_copy.cpp src/session_plugin_verify.cpp
            src/paste_sources.cpp src/session_writers.cpp src/tonematch_assets.cpp
            src/tonematch_asset_kinds.cpp src/tonematch_plugin_files.cpp)
target_include_directories(sonora_session_files PUBLIC include)
target_link_libraries(sonora_session_files PUBLIC sonora_model PRIVATE sonora_platform sonora_sha256)

# Import Session Data (ADR-0123): a pure planner over two snapshots, no disk
# and no POSIX, so it runs on every platform the library builds on.
add_executable(test_session_import tests/test_session_import.cpp)
target_include_directories(test_session_import PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_session_import PRIVATE sonora_session_files)
add_test(NAME session_import COMMAND test_session_import)

# The key a kept session file is known by: every platform, Windows' two
# separators included.
add_executable(test_kept_file_key tests/test_kept_file_key.cpp)
target_include_directories(test_kept_file_key PRIVATE src)
add_test(NAME session_kept_file_key COMMAND test_kept_file_key)

# Cross-session paste (ADR-0142): the planner is pure and runs everywhere;
# the case through the real copier needs its POSIX file handling.
add_executable(test_paste_sources tests/test_paste_sources.cpp)
target_include_directories(test_paste_sources PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_paste_sources PRIVATE sonora_session_files)
if(UNIX)
  target_compile_definitions(test_paste_sources PRIVATE SONORA_TEST_DISK_COPIER=1)
endif()
add_test(NAME session_paste_sources COMMAND test_paste_sources)

if(UNIX)
  # Import Session Data's copier (ADR-0123 decision 3): hard links, synced
  # copies and symlinks in a temporary folder, so POSIX's.
  add_executable(test_session_import_copy tests/test_session_import_copy.cpp)
  target_link_libraries(test_session_import_copy PRIVATE sonora_session_files)
  add_test(NAME session_import_copy COMMAND test_session_import_copy)

  # Writers outside the engine (ADR-0358, update of 2026-12-07): flock, a
  # forked writer killed while it holds its mark, so POSIX's.
  add_executable(test_session_writers tests/test_session_writers.cpp)
  target_link_libraries(test_session_writers PRIVATE sonora_session_files)
  add_test(NAME session_writers COMMAND test_session_writers)

  add_executable(test_session_folder tests/test_session_folder.cpp)
  target_include_directories(test_session_folder PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
  target_link_libraries(test_session_folder PRIVATE sonora_session_files sonora_sha256)
  add_test(NAME session_folder COMMAND test_session_folder)

  # Rotated backups, the autosave and Save As (daw.model.session_mgmt): a
  # fork killed mid-write, symlinks and hard links, so POSIX's.
  add_executable(test_session_copies tests/test_session_copies.cpp)
  target_include_directories(test_session_copies PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
  target_link_libraries(test_session_copies PRIVATE sonora_session_files)
  add_test(NAME session_copies COMMAND test_session_copies)

  # Tone Match models travel with the session (ADR-0323 §2): Save As,
  # backups, a copier killed mid-copy, missing, corrupt and NC at open.
  add_executable(test_session_tonematch_assets tests/test_tonematch_assets.cpp)
  target_include_directories(test_session_tonematch_assets PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
  target_link_libraries(test_session_tonematch_assets PRIVATE sonora_session_files sonora_sha256)
  add_test(NAME session_tonematch_assets COMMAND test_session_tonematch_assets)

  # A Tone Match model held as plugin files (what Apply leaves): missing,
  # corrupt and NC at open, read from the state's file list.
  add_executable(test_session_tonematch_plugin_files tests/test_tonematch_plugin_files.cpp)
  target_include_directories(test_session_tonematch_plugin_files PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
  target_link_libraries(test_session_tonematch_plugin_files PRIVATE sonora_session_files sonora_sha256)
  add_test(NAME session_tonematch_plugin_files COMMAND test_session_tonematch_plugin_files)

  # Tone Match Drum assets (ADR-0325 §2, slice D2b): the Voice pair and the
  # drum card travel too; NC from a separator; missing or corrupt Voice.
  add_executable(test_session_tonematch_drum_assets tests/test_tonematch_drum_assets.cpp)
  target_include_directories(test_session_tonematch_drum_assets PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
  target_link_libraries(test_session_tonematch_drum_assets PRIVATE sonora_session_files sonora_sha256)
  add_test(NAME session_tonematch_drum_assets COMMAND test_session_tonematch_drum_assets)

  # Session templates (ADR-0030): Save as Template and New from Template as
  # the engine's Save Copy In and Save As run them.
  add_executable(test_session_templates tests/test_session_templates.cpp)
  target_include_directories(test_session_templates PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
  target_link_libraries(test_session_templates PRIVATE sonora_session_files sonora_sha256)
  add_test(NAME session_templates COMMAND test_session_templates)

  # Plugin files in the session (ADR-0029 slice 2): placed, synced, carried
  # by Save As and the untitled rename, never through a symlink.
  add_executable(test_session_plugin_files tests/test_session_plugin_files.cpp)
  target_include_directories(test_session_plugin_files PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
  target_link_libraries(test_session_plugin_files PRIVATE sonora_session_files sonora_sha256)
  add_test(NAME session_folder_plugin_files COMMAND test_session_plugin_files)

  # Plugin files verified at open (ADR-0151 §2): tampered, short, missing
  # and linked files refused by name; symlinks, so POSIX's.
  add_executable(test_session_plugin_verify tests/test_session_plugin_verify.cpp)
  target_link_libraries(test_session_plugin_verify PRIVATE sonora_session_files sonora_sha256)
  add_test(NAME session_plugin_verify COMMAND test_session_plugin_verify)
endif()

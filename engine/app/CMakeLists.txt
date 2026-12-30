add_executable(sonora-engine
  src/main.cpp src/exit_watchdog.cpp
  src/device_policy.cpp src/plugin_paths.cpp src/settings_flags.cpp
  src/rate_switch.cpp src/server_rate.cpp src/multi_interface.cpp src/usage.cpp
  src/audio_recovery.cpp src/dropout_wiring.cpp)
target_include_directories(sonora-engine PRIVATE include)
# Headless since M7: interfaces connect on the control socket. Nothing of
# ui/ is linked. On a terminal the engine starts sonora-tui, a separate
# executable, from beside itself; the dependency below only builds it there.
target_link_libraries(sonora-engine PRIVATE
  sonora_control sonora_core sonora_backend_jack sonora_backend_alsa sonora_backend_fake
  sonora_platform
  Threads::Threads)
add_dependencies(sonora-engine sonora-tui)

install(TARGETS sonora-engine RUNTIME DESTINATION bin)

# Memory locking and the quit signals moved behind common/platform
# (process_setup.h, ADR-0008 P3); their tests went with them.

# Compiled in again rather than shared through a library: the test needs one
# file, and an engine/app library is not a target ADR-0007 defines.
add_executable(test_exit_watchdog tests/test_exit_watchdog.cpp src/exit_watchdog.cpp)
target_include_directories(test_exit_watchdog PRIVATE include)
target_link_libraries(test_exit_watchdog PRIVATE Threads::Threads)
add_test(NAME exit_watchdog COMMAND test_exit_watchdog)

# A lost stream set aside and opened again (ADR-0248 amendment).
add_executable(test_audio_recovery tests/test_audio_recovery.cpp src/audio_recovery.cpp)
target_include_directories(test_audio_recovery PRIVATE include)
target_link_libraries(test_audio_recovery PRIVATE sonora_control sonora_backend_fake Threads::Threads)
add_test(NAME audio_recovery COMMAND test_audio_recovery)

# The plugin catalog cache's default path and the image build id (ADR-0012,
# amendment of 2026-10-19, changes A and B).
add_executable(test_plugin_paths tests/test_plugin_paths.cpp src/plugin_paths.cpp)
target_include_directories(test_plugin_paths PRIVATE include)
add_test(NAME plugin_paths COMMAND test_plugin_paths)

add_executable(test_device_policy tests/test_device_policy.cpp src/device_policy.cpp)
target_include_directories(test_device_policy PRIVATE include)
target_link_libraries(test_device_policy PRIVATE sonora_backend_api)
add_test(NAME device_policy COMMAND test_device_policy)

# The Preferences file against the command line (ADR-0204): a flag wins for
# its run.
add_executable(test_settings_flags tests/test_settings_flags.cpp src/settings_flags.cpp)
target_include_directories(test_settings_flags PRIVATE include)
target_link_libraries(test_settings_flags PRIVATE sonora_api)
add_test(NAME settings_flags COMMAND test_settings_flags)

# The rate switch's decision and restart line (ADR-0270), on a fake server.
add_executable(test_rate_switch tests/test_rate_switch.cpp src/rate_switch.cpp)
target_include_directories(test_rate_switch PRIVATE include)
add_test(NAME rate_switch COMMAND test_rate_switch)

# The engine end to end on drivers/fake (ADR-0007 M3): no audio server.
add_test(NAME engine_fake_record
  COMMAND ${CMAKE_COMMAND} -DENGINE=$<TARGET_FILE:sonora-engine>
          -DDIR=${CMAKE_CURRENT_BINARY_DIR}/fake_engine_session
          -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/fake_engine_record.cmake)
set_tests_properties(engine_fake_record PROPERTIES
  SKIP_REGULAR_EXPRESSION "cannot lock memory")

# The Preferences file read at start (ADR-0204): out of range refuses it.
add_test(NAME engine_settings_refusal
  COMMAND ${CMAKE_COMMAND} -DENGINE=$<TARGET_FILE:sonora-engine>
          -DDIR=${CMAKE_CURRENT_BINARY_DIR}/settings_refusal
          -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/engine_settings_refusal.cmake)
# The record folder at start (ADR-0204 amendment of 2026-11-15): an
# unusable one is said and falls back; a usable one takes the session.
add_test(NAME engine_record_folder_start
  COMMAND ${CMAKE_COMMAND} -DENGINE=$<TARGET_FILE:sonora-engine>
          -DDIR=${CMAKE_CURRENT_BINARY_DIR}/record_folder_start
          -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/engine_record_folder_start.cmake)
set_tests_properties(engine_record_folder_start PROPERTIES
  SKIP_REGULAR_EXPRESSION "cannot lock memory")

# One session folder, one engine (the folder lock, common/platform).
add_test(NAME engine_two_engines_one_session
  COMMAND ${CMAKE_COMMAND} -DENGINE=$<TARGET_FILE:sonora-engine>
          -DDIR=${CMAKE_CURRENT_BINARY_DIR}/two_engines_session
          -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/fake_engine_two_engines.cmake)

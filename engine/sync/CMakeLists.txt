# LTC sync (ADR-0007 §1 engine/sync, ADR-0124 amendment of 2026-11-15): the
# audio-thread channel tap and the control-thread runner over drivers/ltc.
# engine/core does not link it: the tap sits after the session as a callback
# decorator, so the core stays unaware of it.
add_library(sonora_sync STATIC
  src/ltc_channel_tap.cpp
  src/ltc_sync_runner.cpp
)
target_include_directories(sonora_sync PUBLIC include)
target_link_libraries(sonora_sync PUBLIC sonora_ltc sonora_api sonora_backend_api sonora_base)

# The tap on the audio thread: channel choice, cushion, no allocation. Run
# under RTSan by the micro build's RT stage.
add_executable(test_sync_ltc_channel_tap tests/test_ltc_channel_tap.cpp)
target_link_libraries(test_sync_ltc_channel_tap PRIVATE sonora_sync)
add_test(NAME sync_ltc_channel_tap COMMAND test_sync_ltc_channel_tap)

# Synthetic LTC at each rate through the tap to the runner: lock, status,
# transport commands, refusals; and generate read back off the output.
add_executable(test_sync_ltc_runner tests/test_ltc_sync_runner.cpp)
target_include_directories(test_sync_ltc_runner PRIVATE ${CMAKE_SOURCE_DIR}/drivers/ltc/testing)
target_link_libraries(test_sync_ltc_runner PRIVATE sonora_sync)
add_test(NAME sync_ltc_runner COMMAND test_sync_ltc_runner)

# sonora-phone: the POSIX sockets, the interface list, getrandom and the JACK
# tap around phone/core (ADR-0361 sections 1, 2 and 5).
add_executable(sonora-phone
  src/main.cpp
  src/http_server.cpp
  src/system_net.cpp
  src/token_store.cpp
  src/stats_log.cpp
  src/audio_taps.cpp)
target_link_libraries(sonora-phone PRIVATE sonora_phone_core sonora_client sonora_jack_tap)
install(TARGETS sonora-phone RUNTIME DESTINATION bin)

# End to end on drivers/fake: the real engine and the helper as processes,
# loopback only, a tone instead of JACK. Run, not linked: sonora-engine and
# sonora-ctl are build-order dependencies.
if(TARGET sonora-engine AND TARGET sonora-ctl)
  add_test(NAME phone_e2e
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/phone_e2e.sh
            $<TARGET_FILE:sonora-engine> $<TARGET_FILE:sonora-phone> $<TARGET_FILE:sonora-ctl>
            ${CMAKE_CURRENT_BINARY_DIR}/e2e)
  set_tests_properties(phone_e2e PROPERTIES SKIP_RETURN_CODE 77)
endif()

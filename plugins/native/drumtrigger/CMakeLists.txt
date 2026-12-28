# AS Drum Trigger (ADR-0400): the detector, the leakage test, the one-shot
# players and the kit hand-over, and the bundles.
add_library(sonora_native_drumtrigger STATIC
  src/drumtrigger.cpp src/descriptor.cpp src/trigger.cpp src/voices.cpp src/kit_slot.cpp)
target_include_directories(sonora_native_drumtrigger PUBLIC include)
target_link_libraries(sonora_native_drumtrigger PUBLIC sonora_native_sdk sonora_dsp PRIVATE sonora_drumkit)

add_executable(test_native_drumtrigger_contract tests/test_contract.cpp)
add_executable(test_native_drumtrigger_trigger tests/test_trigger.cpp)
add_executable(test_native_drumtrigger_rt tests/test_rt.cpp)
foreach(t contract trigger rt)
  target_link_libraries(test_native_drumtrigger_${t} PRIVATE sonora_native_drumtrigger sonora_drumkit)
endforeach()
target_link_libraries(test_native_drumtrigger_rt PRIVATE Threads::Threads)
add_test(NAME native_drumtrigger_contract COMMAND test_native_drumtrigger_contract)
add_test(NAME native_drumtrigger COMMAND test_native_drumtrigger_trigger)
add_test(NAME native_drumtrigger_rt COMMAND test_native_drumtrigger_rt)

# The common harness checks and the CPU figure (--cpu SECONDS), and how much
# attack the leakage test needs (ADR-0400 section 4).
add_executable(test_native_drumtrigger_quality tests/test_quality.cpp)
target_link_libraries(test_native_drumtrigger_quality PRIVATE sonora_native_drumtrigger sonora_drumkit sonora_dsp_measure)
add_test(NAME native_drumtrigger_quality
  COMMAND test_native_drumtrigger_quality ${CMAKE_CURRENT_SOURCE_DIR}/quality.json)
add_executable(test_native_drumtrigger_leakage tests/test_leakage.cpp)
target_include_directories(test_native_drumtrigger_leakage PRIVATE src)
target_link_libraries(test_native_drumtrigger_leakage PRIVATE sonora_native_drumtrigger sonora_drumkit)
add_test(NAME native_drumtrigger_leakage COMMAND test_native_drumtrigger_leakage)

# The two kits the bundle driver loads are written by the build from
# drumkit/fakes.h: an .askit is never committed.
add_executable(sonora_drumtrigger_test_kits tests/make_test_kits.cpp)
target_link_libraries(sonora_drumtrigger_test_kits PRIVATE sonora_drumkit)
set(_kit_a ${CMAKE_CURRENT_BINARY_DIR}/kits/a.askit)
set(_kit_b ${CMAKE_CURRENT_BINARY_DIR}/kits/b.askit)
add_custom_command(OUTPUT ${_kit_a} ${_kit_b}
  COMMAND sonora_drumtrigger_test_kits ${_kit_a} ${_kit_b}
  DEPENDS sonora_drumtrigger_test_kits VERBATIM)
add_custom_target(sonora_drumtrigger_kits DEPENDS ${_kit_a} ${_kit_b})
if(TARGET sonora_native_bundles)
  add_dependencies(sonora_native_bundles sonora_drumtrigger_kits)
  set_property(TARGET sonora_drumkit sonora_platform PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()

# STATE_PARAMS: threshold at its floor and reject off, so the driver's noise
# plays the kit. PROOF_FILE: with no kit the track passes dry, so the driver's
# reset and automation checks run with one loaded.
sonora_native_plugin(drumtrigger FACTORY make_drumtrigger DISPLAY "AS Drum Trigger"
  UID SNdt MONO_UID SMdt LV2_CATEGORY "lv2:DynamicsPlugin" VST3_CATEGORIES "Fx|Dynamics"
  SIDECHAIN FILES SLOT_ID kit SLOT_KIND files SLOT_FILES ${_kit_a} ${_kit_b} PROOF_FILE ${_kit_a}
  STATE_PARAMS "2=-60" "3=0" KEY_PARAM "5=2" TELEMETRY LINK sonora_drumkit sonora_platform)

# AS Drum Trigger (ADR-0400). The contract half: the parameter table, the
# kit's file slot, the latency, and a processor that passes the track dry.
add_library(sonora_native_drumtrigger STATIC src/drumtrigger.cpp src/descriptor.cpp)
target_include_directories(sonora_native_drumtrigger PUBLIC include)
target_link_libraries(sonora_native_drumtrigger PUBLIC sonora_native_sdk sonora_dsp PRIVATE sonora_drumkit)

add_executable(test_native_drumtrigger_contract tests/test_contract.cpp)
target_link_libraries(test_native_drumtrigger_contract PRIVATE sonora_native_drumtrigger sonora_drumkit)
add_test(NAME native_drumtrigger_contract COMMAND test_native_drumtrigger_contract)

# No bundle until the plugin plays (S2): the bundle driver proves that two
# kits sound different, which a dry processor cannot. The ids are fixed here:
#
#   sonora_native_plugin(drumtrigger FACTORY make_drumtrigger DISPLAY "AS Drum Trigger"
#     UID SNdt MONO_UID SMdt LV2_CATEGORY "lv2:DynamicsPlugin" VST3_CATEGORIES "Fx|Dynamics"
#     SIDECHAIN FILES SLOT_ID kit SLOT_KIND files SLOT_FILES <a.askit> <b.askit> TELEMETRY EXPERIMENTAL)
#
# The two kits are written by a build step from drumkit/fakes.h: an .askit is
# never committed. sonora_platform needs POSITION_INDEPENDENT_CODE then.

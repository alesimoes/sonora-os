# Sonora Finisher Track: the Finisher for one instrument, on a track. The
# same core and the same processor class as plugins/native/finisher (which
# is configured first: the suite's directories are added alphabetically), in
# its light plan: one summed analysis, one curve for both channels, a
# decision every fourth hop, no Mid/Side stage and no output ceiling.
# Instrument profiles from ../finisher/data/profiles_track.json.
add_library(sonora_native_finisher_track STATIC src/finisher_track.cpp)
target_include_directories(sonora_native_finisher_track PUBLIC include)
target_link_libraries(sonora_native_finisher_track PUBLIC sonora_native_sdk sonora_native_finisher)

add_library(sonora_native_finisher_track_suite STATIC tests/suite.cpp)
target_include_directories(sonora_native_finisher_track_suite PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../finisher/tests)
target_link_libraries(sonora_native_finisher_track_suite PUBLIC sonora_native_finisher_track sonora_dsp_measure)

sonora_native_quality_test(finisher_track)

# EXPERIMENTAL (ADR-0011 3.5): as the Finisher, until its class figure is
# measured on an idle machine.
sonora_native_plugin(finisher_track FACTORY make_finisher_track DISPLAY "Sonora Finisher Track" UID SNfk MONO_UID SMfk
  LV2_CATEGORY "lv2:EQPlugin" VST3_CATEGORIES "Fx|EQ" FILES SLOT_ID target SLOT_KIND json
  STATE_PARAMS "1=100"
  LINK sonora_native_finisher sonora_native_finisher_core sonora_native_finisher_data sonora_native_tonaltrim_core
       sonora_native_tonaltrim_target
  EXPERIMENTAL TELEMETRY)

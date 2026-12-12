# AS De-Hum, a mains hum and buzz remover (ADR-0370): the hum tracker and
# synthesiser are in common/dsp (hum_tracker.h, hum_synth.h); this is the
# processor around them, its harness suite and the bundles.
add_library(sonora_native_dehum STATIC
  src/dehum.cpp
  src/dehum_finder.cpp
  src/dehum_notch.cpp
  src/dehum_track.cpp)
target_include_directories(sonora_native_dehum PUBLIC include PRIVATE src)
target_link_libraries(sonora_native_dehum PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_dehum_suite STATIC tests/suite.cpp tests/suite_removal.cpp tests/suite_notes.cpp
  tests/suite_control.cpp tests/suite_wav.cpp)
# The test signals are shared with the tracker's own unit test (common/dsp/tests).
target_include_directories(sonora_native_dehum_suite PRIVATE tests ${CMAKE_CURRENT_SOURCE_DIR}/../../../common/dsp/tests)
target_link_libraries(sonora_native_dehum_suite PUBLIC sonora_native_dehum sonora_dsp_measure)

sonora_native_quality_test(dehum)

# The LV2 and VST3 bundles (ADR-0011 N1). Telemetry: the lock lamp, the mains
# frequency and the comb window.
# STATE_PARAMS: at its defaults (Auto, Track) the processor passes the driver's
# sine through until it has locked a hum, which takes about a second of hum, so
# no parameter is heard and a burst leaves nothing to reset. Mains 60 Hz
# (dehum::kMains = 1, value 2) and Notch mode (kMode = 7, value 1) act at once.
sonora_native_plugin(dehum FACTORY make_dehum DISPLAY "AS De-Hum" UID SNdh MONO_UID SMdh
  LV2_CATEGORY "lv2:UtilityPlugin" VST3_CATEGORIES "Fx|Restoration" TELEMETRY
  STATE_PARAMS 1=2 7=1)

# AS Sub, a sub-harmonic generator for bass and kick (plan native-sub).
add_library(sonora_native_sub STATIC src/sub.cpp src/sub_tracker.cpp src/sub_osc.cpp src/kick.cpp)
target_include_directories(sonora_native_sub PUBLIC include PRIVATE src)
target_link_libraries(sonora_native_sub PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_sub_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_sub_suite PUBLIC sonora_native_sub sonora_dsp_measure)

sonora_native_quality_test(sub)

# The LV2 and VST3 bundles (ADR-0011 N1). It processes an input, so a filter
# class, not a generator. BURST_TONE_HZ: its tracker locks only to a
# continuous tone, so the reset proofs' burst is an 82 Hz sine (the default
# burst is cut up every 256 frames and left no state: 0 of 8192 samples
# differed from a fresh instance).
sonora_native_plugin(sub FACTORY make_sub DISPLAY "AS Sub" UID SNsh MONO_UID SMsh
  LV2_CATEGORY "lv2:FilterPlugin" VST3_CATEGORIES "Fx|Filter" TELEMETRY BURST_TONE_HZ 82)

# AS Resonance: dynamic resonance and harshness suppressor (ADR-0397, ADR-0011 N5).
# Tonal Trim's core is linked for its pausable FFT alone (sliced_fft.h).
add_library(sonora_native_resonance STATIC
  src/resonance.cpp src/descriptor.cpp src/band_map.cpp src/detector.cpp src/spectral_engine.cpp)
target_include_directories(sonora_native_resonance PUBLIC include)
target_link_libraries(sonora_native_resonance PUBLIC sonora_native_sdk PRIVATE sonora_native_tonaltrim_core sonora_dsp)

add_library(sonora_native_resonance_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_resonance_suite PUBLIC sonora_native_resonance sonora_dsp_measure)

sonora_native_quality_test(resonance)

# The behaviour suite (ADR-0397 section 6): identity, what is found and what is
# left alone, any level, only while it lasts, delta, mid and side, limits,
# block size, silence, telemetry, no heap call in process().
add_executable(test_dsp_resonance tests/test_resonance.cpp tests/test_resonance_stereo.cpp tests/fixture.cpp)
target_link_libraries(test_dsp_resonance PRIVATE sonora_native_resonance sonora_dsp)
# The counting operator new/delete pair is the test's own, as the bundle driver's.
target_compile_options(test_dsp_resonance PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME dsp_resonance COMMAND test_dsp_resonance)

# The LV2 and VST3 bundles.
sonora_native_plugin(resonance FACTORY make_resonance DISPLAY "AS Resonance" UID SNrs MONO_UID SMrs
  LV2_CATEGORY "lv2:EQPlugin" VST3_CATEGORIES "Fx|EQ" TELEMETRY)

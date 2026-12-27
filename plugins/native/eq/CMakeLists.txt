# Parametric EQ (ADR-0011 N0). The processor is neutral C++17 on common/dsp
# and the SDK; its suite runs in sonora-dsp-measure.
add_library(sonora_native_eq STATIC src/eq.cpp src/eq_params.cpp src/eq_response.cpp)
target_include_directories(sonora_native_eq PUBLIC include)
target_link_libraries(sonora_native_eq PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_eq_suite STATIC tests/suite.cpp tests/suite_bands.cpp)
target_link_libraries(sonora_native_eq_suite PUBLIC sonora_native_eq sonora_dsp_measure)

sonora_native_quality_test(eq)

# The LV2 and VST3 bundles (ADR-0011 N1).
sonora_native_plugin(eq FACTORY make_eq DISPLAY "AS EQ" UID SNeq MONO_UID SMeq
  LV2_CATEGORY "lv2:EQPlugin" VST3_CATEGORIES "Fx|EQ" TELEMETRY
  # The default is zero latency with every band off: no signal memory for the
  # driver's reset check to see. Bell 1 on (eq::kBell1On = 17) at +9 dB
  # (eq::bell(0, 2) = 19) gives it a filter state.
  STATE_PARAMS 17=1 19=9)

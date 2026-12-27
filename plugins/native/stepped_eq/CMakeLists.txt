# AS Stepped EQ (ADR-0408): four bands of stepped frequencies with a
# proportional Q. The processor is neutral C++17 on common/dsp and the SDK.
add_library(sonora_native_stepped_eq STATIC src/stepped_eq.cpp src/descriptor.cpp src/response.cpp)
target_include_directories(sonora_native_stepped_eq PUBLIC include)
target_link_libraries(sonora_native_stepped_eq PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_stepped_eq_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_stepped_eq_suite PUBLIC sonora_native_stepped_eq sonora_dsp_measure)

sonora_native_quality_test(stepped_eq)

# EXPERIMENTAL until benched (ADR-0408): built and tested, not installed, as
# its CPU figure and golden files are still open.
sonora_native_plugin(stepped_eq FACTORY make_stepped_eq DISPLAY "AS Stepped EQ" UID SNse MONO_UID SMse
  LV2_CATEGORY "lv2:EQPlugin" VST3_CATEGORIES "Fx|EQ" TELEMETRY EXPERIMENTAL
  # Flat by default: low mid +9 dB (stepped_eq::kLowMidGain = 6) gives the
  # driver's reset check a filter state to see.
  STATE_PARAMS 6=9)

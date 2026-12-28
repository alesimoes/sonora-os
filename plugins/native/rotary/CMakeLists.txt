# AS Rotary: two-rotor rotating speaker (ADR-0414, ADR-0011 N0 modulation).
add_library(sonora_native_rotary STATIC src/rotary.cpp)
target_include_directories(sonora_native_rotary PUBLIC include)
target_link_libraries(sonora_native_rotary PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_rotary_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_rotary_suite PUBLIC sonora_native_rotary sonora_dsp_measure)

sonora_native_quality_test(rotary)

# The behaviour suite (ADR-0414 section 6): dry identity, mono fold, rotor
# speeds, Doppler, acceleration and brake, block size, no heap call.
add_executable(test_dsp_rotary tests/test_rotary.cpp)
target_link_libraries(test_dsp_rotary PRIVATE sonora_native_rotary)
# The counting operator new/delete pair is the test's own, as the bundle driver's.
target_compile_options(test_dsp_rotary PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME dsp_rotary COMMAND test_dsp_rotary)

# EXPERIMENTAL: built and tested, not installed, until its CPU is benched
# against class A and its golden files exist (ADR-0414 section 7).
sonora_native_plugin(rotary FACTORY make_rotary DISPLAY "AS Rotary" UID SNry MONO_UID SMry
  LV2_CATEGORY "lv2:ModulatorPlugin" VST3_CATEGORIES "Fx|Modulation" TELEMETRY EXPERIMENTAL)

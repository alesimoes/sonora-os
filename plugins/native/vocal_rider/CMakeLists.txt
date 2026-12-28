# AS Vocal Rider: the automatic fader (ADR-0416).
add_library(sonora_native_vocal_rider STATIC src/vocal_rider.cpp src/descriptor.cpp)
target_include_directories(sonora_native_vocal_rider PUBLIC include)
target_link_libraries(sonora_native_vocal_rider PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_vocal_rider_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_vocal_rider_suite PUBLIC sonora_native_vocal_rider sonora_dsp_measure)

sonora_native_quality_test(vocal_rider)

# The behaviour suite (ADR-0416): target, range, idle, attack, channels, blocks.
add_executable(test_dsp_vocal_rider tests/test_vocal_rider.cpp)
target_link_libraries(test_dsp_vocal_rider PRIVATE sonora_native_vocal_rider sonora_dsp_measure)
# The Attack times are checked on the law itself.
target_include_directories(test_dsp_vocal_rider PRIVATE src)
add_test(NAME dsp_vocal_rider COMMAND test_dsp_vocal_rider)

# EXPERIMENTAL: built, not installed, until the CPU is measured inside class A
# (ADR-0011 3.5) and the golden files are generated.
sonora_native_plugin(vocal_rider FACTORY make_vocal_rider DISPLAY "AS Vocal Rider" UID SNvr MONO_UID SMvr
  LV2_CATEGORY "lv2:DynamicsPlugin" VST3_CATEGORIES "Fx|Dynamics" EXPERIMENTAL TELEMETRY)

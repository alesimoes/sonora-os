# AS Clip: a transparent peak clipper before the limiter (plan native-clip).
add_library(sonora_native_clip STATIC src/clip.cpp)
target_include_directories(sonora_native_clip PUBLIC include)
target_link_libraries(sonora_native_clip PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_clip_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_clip_suite PUBLIC sonora_native_clip sonora_dsp_measure)

sonora_native_quality_test(clip)

# MEMORYLESS: at its defaults (Off) a signal under the knee passes bit for bit
# whatever the ADAA history holds, so the driver's burst proof sees no state.
sonora_native_plugin(clip FACTORY make_clip DISPLAY "AS Clip" UID SNcl MONO_UID SMcl
  LV2_CATEGORY "lv2:LimiterPlugin" VST3_CATEGORIES "Fx|Dynamics" TELEMETRY MEMORYLESS)

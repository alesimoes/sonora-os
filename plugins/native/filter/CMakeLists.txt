# AS Filter: resonant ladder low-pass with an envelope (ADR-0415).
add_library(sonora_native_filter STATIC src/filter.cpp src/descriptor.cpp src/filter_response.cpp)
target_include_directories(sonora_native_filter PUBLIC include)
target_link_libraries(sonora_native_filter PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_filter_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_filter_suite PUBLIC sonora_native_filter sonora_dsp_measure)

sonora_native_quality_test(filter)

# The LV2 and VST3 bundles, stereo and mono.
# EXPERIMENTAL: built, not installed, until the CPU is measured inside class B
# (ADR-0415; no bench has run).
sonora_native_plugin(filter FACTORY make_filter DISPLAY "AS Filter" UID SNlf MONO_UID SMlf
  LV2_CATEGORY "lv2:FilterPlugin" VST3_CATEGORIES "Fx|Filter" TELEMETRY EXPERIMENTAL)

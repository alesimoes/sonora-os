# AS Air: fixed-band EQ with a boost-only ultra-high shelf (ADR-0410).
add_library(sonora_native_air STATIC src/air.cpp src/air_params.cpp src/air_bands.cpp src/air_shelf.cpp
  src/air_response.cpp)
target_include_directories(sonora_native_air PUBLIC include)
target_link_libraries(sonora_native_air PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_air_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_air_suite PUBLIC sonora_native_air sonora_dsp_measure)

sonora_native_quality_test(air)

# EXPERIMENTAL: built and tested, not installed, until the CPU is benched
# inside class A and the golden files are generated (ADR-0410).
sonora_native_plugin(air FACTORY make_air DISPLAY "AS Air" UID SNai MONO_UID SMai
  LV2_CATEGORY "lv2:EQPlugin" VST3_CATEGORIES "Fx|EQ" TELEMETRY EXPERIMENTAL)

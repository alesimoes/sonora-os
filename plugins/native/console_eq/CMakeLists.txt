# AS Console EQ (ADR-0405): a three-band console module with a transformer input.
add_library(sonora_native_console_eq STATIC
  src/console_eq.cpp src/console_eq_response.cpp src/eq_chain.cpp src/sections.cpp)
target_include_directories(sonora_native_console_eq PUBLIC include)
target_link_libraries(sonora_native_console_eq PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_console_eq_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_console_eq_suite PUBLIC sonora_native_console_eq sonora_dsp_measure)

sonora_native_quality_test(console_eq)

# EXPERIMENTAL: built and tested, not installed, until the CPU is measured
# inside class B on the reference machine (ADR-0405).
sonora_native_plugin(console_eq FACTORY make_console_eq DISPLAY "AS Console EQ" UID SNce MONO_UID SMce
  LV2_CATEGORY "lv2:EQPlugin" VST3_CATEGORIES "Fx|EQ" EXPERIMENTAL TELEMETRY)

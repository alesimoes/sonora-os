# AS Punch (ADR-0409): a digitally controlled analogue compressor.
add_library(sonora_native_punch STATIC src/curves.cpp src/descriptor.cpp src/punch.cpp src/punch_response.cpp)
target_include_directories(sonora_native_punch PUBLIC include)
target_link_libraries(sonora_native_punch PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_punch_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_punch_suite PUBLIC sonora_native_punch sonora_dsp_measure)

sonora_native_quality_test(punch)

# EXPERIMENTAL: built and tested, not installed, until a bench on the
# reference machine holds it inside its CPU class (ADR-0011 3.5) and the
# golden files are generated.
sonora_native_plugin(punch FACTORY make_punch DISPLAY "AS Punch" UID SNpn MONO_UID SMpn
  LV2_CATEGORY "lv2:CompressorPlugin" VST3_CATEGORIES "Fx|Dynamics" SIDECHAIN TELEMETRY EXPERIMENTAL)

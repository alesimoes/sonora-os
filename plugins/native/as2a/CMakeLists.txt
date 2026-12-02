# AS-2A (ADR-0356): the owner's circuit as a native plugin, the audio path
# and the side chain of common/dsp closed in sub-blocks (as2a.h).
add_library(sonora_native_as2a STATIC src/as2a.cpp)
target_include_directories(sonora_native_as2a PUBLIC include)
target_link_libraries(sonora_native_as2a PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_as2a_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_as2a_suite PUBLIC sonora_native_as2a sonora_dsp_measure)

sonora_native_quality_test(as2a TIMING)

# Parameter table, state, bypass, mix, link, latency and layouts; behaviour
# over time; the loop against a per-sample reference. SONORA_DSP_QUICK=1
# shortens the long noise run (measure::quick()).
foreach(_t params behaviour loop)
  add_executable(test_native_as2a_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_as2a_${_t} PRIVATE tests)
  target_link_libraries(test_native_as2a_${_t} PRIVATE sonora_native_as2a sonora_dsp_measure sonora_dsp)
  add_test(NAME native_as2a_${_t} COMMAND test_native_as2a_${_t})
endforeach()

# The LV2 and VST3 bundles, stereo and mono, with the key input. UIDs
# SNa2 / SMa2 are free (grep of the repository, 2026-12-02).
sonora_native_plugin(as2a FACTORY make_as2a DISPLAY "AS-2A" UID SNa2 MONO_UID SMa2
  LV2_CATEGORY "lv2:CompressorPlugin" VST3_CATEGORIES "Fx|Dynamics" SIDECHAIN TELEMETRY
  # Peak reduction 100 % and gain +20 dB drive the cell hard; the stereo
  # input of the driver is x and -x, which a linked pair averages to no
  # reduction, so link off (as2a::kLink = 6).
  STATE_PARAMS 1=100 2=20 6=0)

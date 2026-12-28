# AS Channel: the console channel strip (ADR-0406). Neutral C++17 on
# common/dsp and the SDK.
add_library(sonora_native_channel STATIC
  src/channel.cpp src/descriptor.cpp src/eq_design.cpp src/eq_section.cpp
  src/dynamics_section.cpp src/response.cpp)
target_include_directories(sonora_native_channel PUBLIC include)
target_link_libraries(sonora_native_channel PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_channel_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_channel_suite PUBLIC sonora_native_channel sonora_dsp_measure)

sonora_native_quality_test(channel)

# Every control, by what it does: gain in dB at the marked frequency, Q width,
# thresholds, ratio, attack, release, order and feed, clicks, no heap call.
add_executable(test_dsp_channel tests/test_channel.cpp tests/test_channel_eq.cpp
  tests/test_channel_dynamics.cpp tests/test_channel_routing.cpp tests/test_channel_controls.cpp
  tests/fixture.cpp)
target_link_libraries(test_dsp_channel PRIVATE sonora_native_channel sonora_dsp)
# The counting operator new/delete pair is the test's own, as the bundle driver's.
target_compile_options(test_dsp_channel PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME dsp_channel COMMAND test_dsp_channel)

# EXPERIMENTAL: built and tested, not installed, until the CPU figure is
# measured on the bench (ADR-0406 section 7).
sonora_native_plugin(channel FACTORY make_channel DISPLAY "AS Channel" UID SNcs MONO_UID SMcs
  LV2_CATEGORY "lv2:EQPlugin" VST3_CATEGORIES "Fx|EQ" SIDECHAIN TELEMETRY EXPERIMENTAL
  # Every band is flat by default: HMF gain 9 dB (channel::kHmfGain = 15)
  # gives the reset check a filter state.
  STATE_PARAMS 15=9)

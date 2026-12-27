# AS Bass Mono: frequency-dependent side width (ADR-0382, ADR-0011 N0).
add_library(sonora_native_bass_mono STATIC src/bass_mono.cpp src/side_crossover.cpp)
target_include_directories(sonora_native_bass_mono PUBLIC include)
target_link_libraries(sonora_native_bass_mono PUBLIC sonora_native_sdk sonora_dsp)

add_library(sonora_native_bass_mono_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_bass_mono_suite PUBLIC sonora_native_bass_mono sonora_dsp_measure)

sonora_native_quality_test(bass_mono)

# The behaviour suite (plan section 7): mono fold, transparency, response per
# slope, defaults, automation, no heap call in process(), mid untouched.
add_executable(test_dsp_bass_mono tests/test_bass_mono.cpp)
target_link_libraries(test_dsp_bass_mono PRIVATE sonora_native_bass_mono)
# The counting operator new/delete pair is the test's own, as the bundle driver's.
target_compile_options(test_dsp_bass_mono PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME dsp_bass_mono COMMAND test_dsp_bass_mono)

# Slope 4 "Clean": phase, leak, no notch, descriptor (ADR-0382 amendment 3).
add_executable(test_dsp_bass_mono_phase tests/test_bass_mono_phase.cpp)
target_link_libraries(test_dsp_bass_mono_phase PRIVATE sonora_native_bass_mono)
add_test(NAME dsp_bass_mono_phase COMMAND test_dsp_bass_mono_phase)

# The public side crossover header the Finisher reuses.
add_executable(test_dsp_bass_mono_side_crossover tests/test_side_crossover_api.cpp)
target_link_libraries(test_dsp_bass_mono_side_crossover PRIVATE sonora_native_bass_mono)
add_test(NAME dsp_bass_mono_side_crossover COMMAND test_dsp_bass_mono_side_crossover)

# ADR-0388: Clean on the dial, the copy's fade, Listen Removed, the meters
# and old states.
add_executable(test_dsp_bass_mono_v2 tests/test_bass_mono_v2.cpp)
target_link_libraries(test_dsp_bass_mono_v2 PRIVATE sonora_native_bass_mono)
add_test(NAME dsp_bass_mono_v2 COMMAND test_dsp_bass_mono_v2)

# The LV2 and VST3 bundles (ADR-0011 N1). MEMORYLESS: the mono bundle copies
# its input (no side, nothing to filter), so the driver's "a burst left state
# that reset() cleared" proof has nothing to see there; the stereo reset is
# held by the suite's check_reset (native_bass_mono).
sonora_native_plugin(bass_mono FACTORY make_bass_mono DISPLAY "AS Bass Mono" UID SNbm MONO_UID SMbm
  LV2_CATEGORY "lv2:SpatialPlugin" VST3_CATEGORIES "Fx|Spatial" MEMORYLESS PASSTHROUGH_MONO TELEMETRY)

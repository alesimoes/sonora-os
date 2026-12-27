# AS Stereo Lock: per-band L/R balance and correlation correction (ADR-0383, ADR-0011 N1).
add_library(sonora_native_stereo_lock STATIC
  src/stereo_lock.cpp src/descriptor_params.cpp src/descriptor_ui.cpp src/band_tracker.cpp src/band_corrector.cpp
  src/narrow_law.cpp src/band_compressor.cpp src/band_monitor.cpp)
target_include_directories(sonora_native_stereo_lock PUBLIC include)
target_link_libraries(sonora_native_stereo_lock PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_stereo_lock_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_stereo_lock_suite PUBLIC sonora_native_stereo_lock sonora_dsp_measure)

sonora_native_quality_test(stereo_lock)

# The behaviour suite (plan section 7): bit-exact idle and bypass, balance,
# correlation, never wider, no pumping, ballistics, crossover sum and sweep,
# silence, telemetry, no heap call in process(). Reaches the band classes
# directly, so it sees src/.
add_executable(test_dsp_stereo_lock tests/test_stereo_lock.cpp tests/test_stereo_lock_bands.cpp tests/fixture.cpp tests/main.cpp)
target_include_directories(test_dsp_stereo_lock PRIVATE src)
target_link_libraries(test_dsp_stereo_lock PRIVATE sonora_native_stereo_lock sonora_dsp)
# The counting operator new/delete pair is the test's own, as the bundle driver's.
target_compile_options(test_dsp_stereo_lock PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME dsp_stereo_lock COMMAND test_dsp_stereo_lock)

# v2 (ADR-0388): the proportional law, its timing, old states, the per-band
# compressor, solo and monitor.
add_executable(test_dsp_stereo_lock_v2 tests/test_stereo_lock_law.cpp tests/test_stereo_lock_comp.cpp
  tests/test_stereo_lock_monitor.cpp tests/fixture.cpp tests/main_v2.cpp)
target_include_directories(test_dsp_stereo_lock_v2 PRIVATE src)
target_link_libraries(test_dsp_stereo_lock_v2 PRIVATE sonora_native_stereo_lock sonora_dsp)
target_compile_options(test_dsp_stereo_lock_v2 PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME dsp_stereo_lock_v2 COMMAND test_dsp_stereo_lock_v2)

# The LV2 and VST3 bundles. MEMORYLESS and PASSTHROUGH_MONO as AS Bass Mono:
# the mono bundle copies its input; the stereo reset is held by the suite.
# TELEMETRY: the per-band readings and the levels reach the host's block.
sonora_native_plugin(stereo_lock FACTORY make_stereo_lock DISPLAY "AS Stereo Lock" UID SNsl MONO_UID SMsl
  LV2_CATEGORY "lv2:SpatialPlugin" VST3_CATEGORIES "Fx|Spatial" MEMORYLESS PASSTHROUGH_MONO TELEMETRY)

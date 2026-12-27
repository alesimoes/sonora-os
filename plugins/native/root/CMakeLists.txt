# AS Root: a low boost that follows the note a guitar plays (ADR-0413).
add_library(sonora_native_root STATIC
  src/root.cpp src/root_core.cpp src/root_tone.cpp src/root_tail.cpp src/root_guard.cpp src/descriptor.cpp)
target_include_directories(sonora_native_root PUBLIC include PRIVATE src)
target_link_libraries(sonora_native_root PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_root_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_root_suite PUBLIC sonora_native_root sonora_dsp_measure)

sonora_native_quality_test(root)

# The behaviour suite (ADR-0413 section 7).
add_executable(test_dsp_root tests/test_root.cpp)
target_link_libraries(test_dsp_root PRIVATE sonora_native_root sonora_dsp sonora_dsp_measure)
# The counting operator new/delete pair is the test's own, as the bundle driver's.
target_compile_options(test_dsp_root PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME dsp_root COMMAND test_dsp_root)

# The LV2 and VST3 bundles, with the key input that ducks what is added.
# STATE_PARAMS: at its defaults there is no note and so no signal memory; the
# driver's reset checks run with a note set. EXPERIMENTAL: not installed until
# the CPU is benched inside class A (ADR-0413 section 8).
sonora_native_plugin(root FACTORY make_root DISPLAY "AS Root" UID SNrt MONO_UID SMrt
  LV2_CATEGORY "lv2:EQPlugin" VST3_CATEGORIES "Fx|EQ" SIDECHAIN TELEMETRY EXPERIMENTAL
  STATE_PARAMS "1=100")

# AS Exciter: parallel harmonic enhancer, a high side and a low side (ADR-0411).
add_library(sonora_native_exciter STATIC src/exciter.cpp src/exciter_core.cpp src/descriptor.cpp)
target_include_directories(sonora_native_exciter PUBLIC include)
target_link_libraries(sonora_native_exciter PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_exciter_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_exciter_suite PUBLIC sonora_native_exciter sonora_dsp_measure)

sonora_native_quality_test(exciter)

# The behaviour suite (ADR-0411 section 5): identity at Mix 0, what each side
# adds and leaves alone, aliasing, the listen switch and the bounce, block
# size, silence, no heap call in process().
add_executable(test_dsp_exciter tests/test_exciter.cpp)
target_link_libraries(test_dsp_exciter PRIVATE sonora_native_exciter sonora_dsp sonora_dsp_measure)
# The counting operator new/delete pair is the test's own, as the bundle driver's.
target_compile_options(test_dsp_exciter PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME dsp_exciter COMMAND test_dsp_exciter)

# The LV2 and VST3 bundles. EXPERIMENTAL: not installed until the CPU is
# benched inside class B (ADR-0411 section 6).
sonora_native_plugin(exciter FACTORY make_exciter DISPLAY "AS Exciter" UID SNex MONO_UID SMex
  LV2_CATEGORY "lv2:DistortionPlugin" VST3_CATEGORIES "Fx|Distortion" TELEMETRY EXPERIMENTAL)

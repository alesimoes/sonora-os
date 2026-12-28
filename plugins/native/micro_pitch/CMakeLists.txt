# AS Micro Pitch: dual detune and doubler (ADR-0407, ADR-0011 N0).
add_library(sonora_native_micro_pitch STATIC src/micro_pitch.cpp src/splice_voice.cpp)
target_include_directories(sonora_native_micro_pitch PUBLIC include PRIVATE src)
target_link_libraries(sonora_native_micro_pitch PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_micro_pitch_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_micro_pitch_suite PUBLIC sonora_native_micro_pitch sonora_dsp_measure)

sonora_native_quality_test(micro_pitch)

# Behaviour: shift, delay, mono sum, low cut, splices, no heap call in process().
add_executable(test_dsp_micro_pitch tests/test_micro_pitch.cpp)
target_link_libraries(test_dsp_micro_pitch PRIVATE sonora_native_micro_pitch sonora_dsp_measure sonora_dsp)
# The splice voice's own header: the average delay is read off it.
target_include_directories(test_dsp_micro_pitch PRIVATE src)
# The counting operator new/delete pair is the test's own, as the bundle driver's.
target_compile_options(test_dsp_micro_pitch PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME dsp_micro_pitch COMMAND test_dsp_micro_pitch)

# EXPERIMENTAL (built, not installed) until a bench on the reference machine
# holds its class and the golden files are recorded.
sonora_native_plugin(micro_pitch FACTORY make_micro_pitch DISPLAY "AS Micro Pitch" UID SNmp MONO_UID SMmp
  LV2_CATEGORY "lv2:ModulatorPlugin" VST3_CATEGORIES "Fx|Modulation|Pitch Shift" EXPERIMENTAL TELEMETRY)

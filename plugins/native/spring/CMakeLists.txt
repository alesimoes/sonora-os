# AS Spring: spring reverb, studio pair and amp tank (ADR-0412).
add_library(sonora_native_spring STATIC src/spring.cpp src/spring_line.cpp src/descriptor.cpp)
target_include_directories(sonora_native_spring PUBLIC include)
target_link_libraries(sonora_native_spring PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_spring_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_spring_suite PUBLIC sonora_native_spring sonora_dsp_measure)

sonora_native_quality_test(spring)

# Behaviour (ADR-0412 section 4): onset and pre-delay, decay, chirp, mono
# fold, low cut, dry at unity, block size, no heap call in process().
add_executable(test_dsp_spring tests/test_spring.cpp)
target_link_libraries(test_dsp_spring PRIVATE sonora_native_spring sonora_dsp)
# The loop's gain law is checked on the line itself.
target_include_directories(test_dsp_spring PRIVATE src)
# The counting operator new/delete pair is the test's own.
target_compile_options(test_dsp_spring PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME dsp_spring COMMAND test_dsp_spring)

# The LV2 and VST3 bundles, stereo and mono. EXPERIMENTAL: built, not
# installed, until the CPU is measured inside class C and the golden files
# are rendered.
sonora_native_plugin(spring FACTORY make_spring DISPLAY "AS Spring" UID SNsg MONO_UID SMsg
  LV2_CATEGORY "lv2:ReverbPlugin" VST3_CATEGORIES "Fx|Reverb" EXPERIMENTAL TELEMETRY WIDEN)

# Plucked-string synthesis (ADR-0381 §1.4): an extended Karplus-Strong string
# for AS Guitar Layer's offline render. Neutral (ADR-0008 §1): standard C++17
# only, no I/O, no threads, no platform header. Offline: start() allocates.
add_library(sonora_pluck STATIC src/pluck_string.cpp src/pluck_tuning.cpp)
target_include_directories(sonora_pluck PUBLIC include)
target_compile_features(sonora_pluck PUBLIC cxx_std_17)

# Named dsp_*: the Portable (MSVC) job runs `ctest -R 'dsp_|native_'`.
# Sample-count driven, no wall clock.
add_executable(dsp_pluck_synth tests/test_pluck_synth.cpp)
target_link_libraries(dsp_pluck_synth PRIVATE sonora_pluck)
add_test(NAME dsp_pluck_synth COMMAND dsp_pluck_synth)

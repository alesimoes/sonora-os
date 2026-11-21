# Tonal Trim, the adaptive +/-3 dB master EQ (ADR-0333, plan
# dsp.master_adaptive_eq). Slice A: the core (the fixed hop grid, the STFT
# analysis, the decider and the linear-phase FIR applier), a neutral C++17
# library tested without the host. Slice B: the SDK processor on top of it
# (sonora_native_tonaltrim), its harness suite and the bundle.
add_library(sonora_native_tonaltrim_core STATIC
  src/config.cpp
  src/bands.cpp
  src/analyzer.cpp
  src/decider.cpp
  src/fir_applier.cpp
  src/core.cpp)
target_include_directories(sonora_native_tonaltrim_core PUBLIC include)
target_link_libraries(sonora_native_tonaltrim_core PUBLIC sonora_dsp)

# One executable per behaviour area (plan §7); labelled `native` by the
# root's sonora_label_module_tests(plugins/native native).
foreach(_t neutral decisions determinism applier)
  add_executable(test_native_tonaltrim_${_t} tests/test_${_t}.cpp)
  target_link_libraries(test_native_tonaltrim_${_t} PRIVATE sonora_native_tonaltrim_core)
  add_test(NAME native_tonaltrim_${_t} COMMAND test_native_tonaltrim_${_t})
endforeach()

# The §3.5 CPU figure is a tool run by hand (wall clock); ctest only keeps
# it building and running.
add_executable(bench_native_tonaltrim tests/bench_tonaltrim.cpp)
target_link_libraries(bench_native_tonaltrim PRIVATE sonora_native_tonaltrim_core)
add_test(NAME native_tonaltrim_bench_smoke COMMAND bench_native_tonaltrim --smoke)

# The SDK processor (slice B), Live quality only (ADR-0333 section 6).
add_library(sonora_native_tonaltrim STATIC src/processor.cpp)
target_include_directories(sonora_native_tonaltrim PUBLIC include)
target_link_libraries(sonora_native_tonaltrim PUBLIC sonora_native_sdk sonora_native_tonaltrim_core PRIVATE sonora_dsp)

add_library(sonora_native_tonaltrim_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_tonaltrim_suite PUBLIC sonora_native_tonaltrim sonora_dsp_measure)

sonora_native_quality_test(tonaltrim)

sonora_native_plugin(tonaltrim FACTORY make_tonaltrim DISPLAY "Sonora Tonal Trim" UID SNtt MONO_UID SMtt
  LV2_CATEGORY "lv2:EQPlugin" VST3_CATEGORIES "Fx|EQ" EXPERIMENTAL)

# Slice C: the target sources (JSON shape, Master Assistant report,
# reference spectrum, factory tilts). Offline code, kept apart from the
# audio-thread core; the processor copies the finished 24 values into Params.
add_library(sonora_native_tonaltrim_target STATIC src/target.cpp)
target_include_directories(sonora_native_tonaltrim_target PUBLIC include)
target_link_libraries(sonora_native_tonaltrim_target PUBLIC sonora_native_tonaltrim_core sonora_json)
add_executable(test_native_tonaltrim_target tests/test_target.cpp)
target_link_libraries(test_native_tonaltrim_target PRIVATE sonora_native_tonaltrim_target)
add_test(NAME native_tonaltrim_target COMMAND test_native_tonaltrim_target)

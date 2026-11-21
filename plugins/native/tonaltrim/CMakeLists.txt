# Tonal Trim, the adaptive +/-3 dB master EQ (ADR-0333, plan
# dsp.master_adaptive_eq). This is slice A, the core: the fixed hop grid,
# the STFT analysis, the decider and the linear-phase FIR applier, as a
# neutral C++17 library tested without the host. The SDK processor, its
# descriptor and the bundle (slice B) build on sonora_native_tonaltrim_core;
# until they land nothing is installed.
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

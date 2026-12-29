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
  src/fir_low_guard.cpp
  src/core.cpp
  src/match_geometry.cpp
  src/match_engine.cpp
  src/match_phases.cpp
  src/match_lock.cpp
  src/sliced_fft.cpp)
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

add_executable(bench_native_tonaltrim_match tests/bench_tonaltrim_match.cpp)
target_link_libraries(bench_native_tonaltrim_match PRIVATE sonora_native_tonaltrim sonora_json)
add_test(NAME native_tonaltrim_match_bench_smoke COMMAND bench_native_tonaltrim_match --smoke)

# Slice C: the target sources (JSON shape, Master Assistant report,
# reference spectrum, factory tilts) and the file slot's hand-over to the
# audio thread (target_slot). Offline code, kept apart from the audio-thread
# core; the processor copies the finished 24 values into Params.
add_library(sonora_native_tonaltrim_target STATIC src/target.cpp src/target_slot.cpp src/match_target.cpp
  src/match_target_slot.cpp)
target_include_directories(sonora_native_tonaltrim_target PUBLIC include)
target_link_libraries(sonora_native_tonaltrim_target PUBLIC sonora_native_tonaltrim_core sonora_json)

# The SDK processor (slice B), Live quality only (ADR-0333 section 6).
add_library(sonora_native_tonaltrim STATIC src/processor.cpp src/learned_text.cpp)
target_include_directories(sonora_native_tonaltrim PUBLIC include)
target_link_libraries(sonora_native_tonaltrim PUBLIC sonora_native_sdk sonora_native_tonaltrim_core sonora_native_tonaltrim_target PRIVATE sonora_dsp)

add_library(sonora_native_tonaltrim_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_tonaltrim_suite PUBLIC sonora_native_tonaltrim sonora_dsp_measure)

sonora_native_quality_test(tonaltrim)

# A recording as the reference (tonaltrim_reference.h): decoded with
# common/audiofile and measured by the Match engine. Linux only, like the
# cabinet's file reader (the neutral build compiles common/audiofile, but the
# file test has not run under MSVC); elsewhere the bundles keep the JSON-only
# factory.
set(_tonaltrim_factory make_tonaltrim)
set(_tonaltrim_link sonora_native_tonaltrim_core sonora_native_tonaltrim_target)
if(TARGET sonora_audiofile AND SONORA_PLATFORM STREQUAL "linux")
  add_library(sonora_native_tonaltrim_file STATIC src/reference_file.cpp)
  target_link_libraries(sonora_native_tonaltrim_file PUBLIC sonora_native_tonaltrim PRIVATE sonora_audiofile)
  # The bundles are shared objects and the reader's libraries are linked into
  # them privately: position-independent, as the cabinet's reader asks too.
  set_property(TARGET sonora_audiofile sonora_platform PROPERTY POSITION_INDEPENDENT_CODE ON)
  set(_tonaltrim_factory make_tonaltrim_plugin)
  list(APPEND _tonaltrim_link sonora_native_tonaltrim_file)

  # Pink and white noise written as WAV and read back as references: the
  # measured slope, the 24-band shape both give the adaptive mode, the slot
  # (extensions, refusals) and Match steering to a recording end to end.
  add_executable(test_native_tonaltrim_reference_file tests/test_reference_file.cpp)
  target_link_libraries(test_native_tonaltrim_reference_file PRIVATE sonora_native_tonaltrim_file sonora_dsp_measure)
  add_test(NAME native_tonaltrim_reference_file COMMAND test_native_tonaltrim_reference_file)
endif()

sonora_native_plugin(tonaltrim FACTORY ${_tonaltrim_factory} DISPLAY "AS Tonal Trim" UID SNtt MONO_UID SMtt
  LV2_CATEGORY "lv2:EQPlugin" VST3_CATEGORIES "Fx|EQ" DATA FILES SLOT_ID target SLOT_KIND json
  STATE_PARAMS "1=100" "4=100" "9=3" LINK ${_tonaltrim_link}
  TELEMETRY)

add_executable(test_native_tonaltrim_target tests/test_target.cpp)
target_link_libraries(test_native_tonaltrim_target PRIVATE sonora_native_tonaltrim_target)
add_test(NAME native_tonaltrim_target COMMAND test_native_tonaltrim_target)

# The target wired into the processor (the "target" file slot, the choice,
# state, a bad file): driven through process(), as a host does.
add_executable(test_native_tonaltrim_wire tests/test_wire.cpp)
target_link_libraries(test_native_tonaltrim_wire PRIVATE sonora_native_tonaltrim)
add_test(NAME native_tonaltrim_wire COMMAND test_native_tonaltrim_wire)

# The telemetry and the trim layout the editor reads (ADR-0345, F2): the
# frame against the core, what process() publishes, no allocation, and the
# generated descriptor's ids.
add_executable(test_native_tonaltrim_ui tests/test_ui.cpp)
target_link_libraries(test_native_tonaltrim_ui PRIVATE sonora_native_tonaltrim sonora_json)
add_test(NAME native_tonaltrim_ui COMMAND test_native_tonaltrim_ui)

# Match mode (plan tonaltrim.match_mode): the engine without the host (static
# match, notes not copied, exact latency, silence, block independence), the
# target file with weights, and the mode wired into the processor.
# match_converge: end to end through the processor, scored with the metric of
# tools/timbre_match.py (ADR-0385 amendment 1): the target is reached, never
# worse than the unprocessed track, held, and restored from the state.
# match_profile: the engine alone against the owner's session (ADR-0385
# amendment 2): a small per-band profile with a loud low band is applied as
# asked, and the measurement does not depend on where the listening started.
# match_level: level neutrality by design, a reference that covers part of the
# band, and the roles (plan native-finishers-v2).
# match_lock: a locked correction does not move with the programme (ADR-0385
# amendment 4), whenever it is locked, and a saved one opens as it was.
foreach(_t match_engine match_target match_wire match_converge match_profile match_level match_lock match_learn)
  add_executable(test_native_tonaltrim_${_t} tests/test_${_t}.cpp)
  add_test(NAME native_tonaltrim_${_t} COMMAND test_native_tonaltrim_${_t})
endforeach()
target_link_libraries(test_native_tonaltrim_match_engine PRIVATE sonora_native_tonaltrim_core)
target_link_libraries(test_native_tonaltrim_match_profile PRIVATE sonora_native_tonaltrim_core)
target_link_libraries(test_native_tonaltrim_match_target PRIVATE sonora_native_tonaltrim_target)
target_link_libraries(test_native_tonaltrim_match_wire PRIVATE sonora_native_tonaltrim sonora_json)
target_link_libraries(test_native_tonaltrim_match_converge PRIVATE sonora_native_tonaltrim sonora_json sonora_dsp)
target_link_libraries(test_native_tonaltrim_match_level PRIVATE sonora_native_tonaltrim sonora_dsp)
target_link_libraries(test_native_tonaltrim_match_lock PRIVATE sonora_native_tonaltrim sonora_dsp)
target_link_libraries(test_native_tonaltrim_match_learn PRIVATE sonora_native_tonaltrim sonora_dsp)

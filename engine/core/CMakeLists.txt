# Session::process() and everything it calls: the real-time path. Does not
# link contracts/api; the core knows nothing about the wire protocol. Links
# contracts/backend because Session implements ProcessCallback, and no
# driver: a backend reaches the session only through that interface.
# PluginChainRunner on its own, an OBJECT library like
# sonora_plugin_client_rt, so engine/plugin_client's A3 reachability test
# can hold its object to the audio thread's allowlist.
add_library(sonora_core_chain_runner OBJECT src/plugin_chain_runner.cpp)
target_include_directories(sonora_core_chain_runner PUBLIC include)
target_link_libraries(sonora_core_chain_runner PUBLIC sonora_base sonora_plugin_client)

# The processing graph's scheduler, levels and workers (ADR-0063): globbed,
# so its slices add files without touching this list.
file(GLOB _sonora_core_graph_sources CONFIGURE_DEPENDS src/graph_*.cpp)
add_library(sonora_core STATIC
  ${_sonora_core_graph_sources}
  src/session.cpp
  src/session_capture.cpp
  src/track_filter_hook.cpp
  src/automation_apply.cpp
  src/automation_fader.cpp
  src/automation_apply_strips.cpp
  src/strip_automation.cpp
  src/monitor_tap.cpp
  src/balance_tap.cpp
  src/monitor_section.cpp
  src/direct_monitor.cpp
  src/session_monitor.cpp
  src/solo_routes.cpp
  src/edge_ramp.cpp
  src/path_sink.cpp
  src/click.cpp
  src/loop_preview_voice.cpp
  src/latency_probe.cpp
  src/device_alignment.cpp
  src/device_pad.cpp
  src/track.cpp
  src/disk_thread.cpp
  src/loop_take.cpp
  src/playback_plan.cpp
  src/plan_graph.cpp
  src/plan_exchange.cpp
  src/disk_reader.cpp
  src/disk_reader_files.cpp
  $<TARGET_OBJECTS:sonora_core_chain_runner>
)
target_include_directories(sonora_core PUBLIC include)
# engine/plugin_client: ADR-0007's edge engine/core -> engine/plugin_client.
# PluginChainRunner calls its audio-thread half (ADR-0012 §7.2); the core
# links no plugin SDK and starts no host. sonora_plugin_client links
# common/platform PRIVATE, so this edge does not open engine/core ->
# common/platform (ADR-0007 §1): a platform include here fails to compile.
# common/dsp for the track and master meters only (ADR-0011 §1.3); Session
# holds them, so the edge is PUBLIC.
target_link_libraries(sonora_core PUBLIC
  sonora_base sonora_backend_api sonora_audiofile sonora_plugin_client sonora_dsp Threads::Threads)

# ADR-0063's tests, one executable per tests/test_graph_<name>.cpp, run as
# ctest graph_<name>. Threads: the worker pool's tests start threads.
file(GLOB _sonora_core_graph_tests CONFIGURE_DEPENDS tests/test_graph_*.cpp)
foreach(_src IN LISTS _sonora_core_graph_tests)
  get_filename_component(_exe ${_src} NAME_WE)
  string(REGEX REPLACE "^test_" "" _name ${_exe})
  add_executable(${_exe} ${_src})
  target_link_libraries(${_exe} PRIVATE sonora_core Threads::Threads)
  add_test(NAME ${_name} COMMAND ${_exe})
endforeach()

# ADR-0063 through Session::process(): real workers equal serial bit for bit
# with no heap on the audio thread, drops never touch the take, a drop ramps
# in its own buffer, a pool that cannot start fails creation.
add_executable(test_session_parallel tests/test_session_parallel.cpp)
target_link_libraries(test_session_parallel PRIVATE sonora_core Threads::Threads)
add_test(NAME session_parallel COMMAND test_session_parallel)

add_executable(test_session_process tests/test_session_process.cpp)
target_link_libraries(test_session_process PRIVATE sonora_core)
add_test(NAME session_process COMMAND test_session_process)

# ADR-0271: 128 tracks, any input on any track, no allocation in process().
add_executable(test_track_capacity tests/test_track_capacity.cpp)
target_link_libraries(test_track_capacity PRIVATE sonora_core)
add_test(NAME track_capacity COMMAND test_track_capacity)

# ADR-0007 §7: the core tests against drivers/fake, the backend's own fake,
# never a private mock of it. A test-only edge; sonora_core itself links no
# driver.
add_executable(test_record_fake tests/test_record_fake.cpp)
target_link_libraries(test_record_fake PRIVATE sonora_core sonora_backend_fake)
add_test(NAME record_fake COMMAND test_record_fake)

# The session folder through std::filesystem (ADR-0008 P1): a path that is a
# file refuses the take.
add_executable(test_session_dirs tests/test_session_dirs.cpp)
target_link_libraries(test_session_dirs PRIVATE sonora_core)
add_test(NAME session_dirs COMMAND test_session_dirs)

# ADR-0009 §4.1's required stress test; CI runs it under TSan.
add_executable(test_plan_exchange tests/test_plan_exchange.cpp)
target_link_libraries(test_plan_exchange PRIVATE sonora_core)
add_test(NAME plan_exchange COMMAND test_plan_exchange)

add_executable(test_disk_reader tests/test_disk_reader.cpp)
target_link_libraries(test_disk_reader PRIVATE sonora_core)
add_test(NAME disk_reader COMMAND test_disk_reader)
add_executable(test_disk_reader_lost tests/test_disk_reader_lost.cpp)
target_link_libraries(test_disk_reader_lost PRIVATE sonora_core)
add_test(NAME disk_reader_lost COMMAND test_disk_reader_lost)
# Counts its own descriptors in /proc/self/fd under a lowered RLIMIT_NOFILE.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(test_disk_reader_files tests/test_disk_reader_files.cpp)
  target_link_libraries(test_disk_reader_files PRIVATE sonora_core)
  add_test(NAME disk_reader_files COMMAND test_disk_reader_files)
endif()

# ADR-0271: the pool sized for 128 tracks lets a loop change and a locate
# with an edit pending land.
add_executable(test_reader_capacity tests/test_reader_capacity.cpp)
target_link_libraries(test_reader_capacity PRIVATE sonora_core)
add_test(NAME reader_capacity COMMAND test_reader_capacity)

add_executable(test_playback_mix tests/test_playback_mix.cpp)
target_link_libraries(test_playback_mix PRIVATE sonora_core)
add_test(NAME playback_mix COMMAND test_playback_mix)

# ADR-0012 checklist 3: insert chains and PDC in the plan. The 2048-frame
# alignment on a test runner with a declared latency, the clamp and the
# delay-line pool cap, a latency change by swap, no allocation in process().
add_executable(test_plan_pdc tests/test_plan_pdc.cpp)
target_link_libraries(test_plan_pdc PRIVATE sonora_core)
add_test(NAME plan_pdc COMMAND test_plan_pdc)
# ADR-0012 7.3, amendment 2026-12-08: the engine's PDC sizing aligns every
# one of 256 tracks (the 128-line pool left half of them short).
add_executable(test_pdc_limits tests/test_pdc_limits.cpp)
target_link_libraries(test_pdc_limits PRIVATE sonora_core)
add_test(NAME pdc_limits COMMAND test_pdc_limits)

add_executable(test_sends tests/test_sends.cpp)
target_link_libraries(test_sends PRIVATE sonora_core)
add_test(NAME sends COMMAND test_sends)
add_executable(test_routing tests/test_routing.cpp)
target_link_libraries(test_routing PRIVATE sonora_core)
add_test(NAME routing COMMAND test_routing)
add_executable(test_direct_hw_outputs tests/test_direct_hw_outputs.cpp)
target_link_libraries(test_direct_hw_outputs PRIVATE sonora_core)
add_test(NAME direct_hw_outputs COMMAND test_direct_hw_outputs)
# Insert chains on the returns and the Master, the returns' meters (ADR-0244).
add_executable(test_strip_chains tests/test_strip_chains.cpp)
target_link_libraries(test_strip_chains PRIVATE sonora_core)
add_test(NAME strip_chains COMMAND test_strip_chains)
# Automatic delay compensation as a null test over every routing (ADR-0012 §7.3).
add_executable(test_pdc_null tests/test_pdc_null.cpp)
target_link_libraries(test_pdc_null PRIVATE sonora_core)
add_test(NAME pdc_null COMMAND test_pdc_null)
# One alignment target across interfaces (ADR-0289 �3): the per-device
# pads and two FakeDeviceSet interfaces stepped by periods.
add_executable(test_device_alignment tests/test_device_alignment.cpp)
target_link_libraries(test_device_alignment PRIVATE sonora_core sonora_backend_fake_devices)
add_test(NAME device_alignment COMMAND test_device_alignment)
# The runner's end() once per begun callback, a fenced last chain included;
# one fader and chain per bus, one Master chain (ADR-0244).
# ADR-0367: a mono track widened by an insert plays stereo.
add_executable(test_widened_track tests/test_widened_track.cpp)
target_link_libraries(test_widened_track PRIVATE sonora_core)
add_test(NAME widened_track COMMAND test_widened_track)

# The strip filters after the source, before the inserts (ADR-0371).
add_executable(test_track_filters tests/test_track_filters.cpp)
target_link_libraries(test_track_filters PRIVATE sonora_core)
add_test(NAME track_filters COMMAND test_track_filters)
# The input trim and phase before them (ADR-0387).
add_executable(test_track_input_stage tests/test_track_input_stage.cpp)
target_link_libraries(test_track_input_stage PRIVATE sonora_core)
add_test(NAME track_input_stage COMMAND test_track_input_stage)

add_executable(test_chain_end tests/test_chain_end.cpp)
target_link_libraries(test_chain_end PRIVATE sonora_core)
add_test(NAME chain_end COMMAND test_chain_end)
# A strip rerouted at a swap crossfades, undelayed and through PDC lines
# (ADR-0202).
add_executable(test_edge_ramp tests/test_edge_ramp.cpp)
target_link_libraries(test_edge_ramp PRIVATE sonora_core)
add_test(NAME edge_ramp COMMAND test_edge_ramp)

# Takes closed while rolling, by in-band boundary records (timeline-model.md,
# "Closing a take while rolling"), and the take-epoch race's regression test.
# CI runs it under TSan.
add_executable(test_take_boundaries tests/test_take_boundaries.cpp)
target_link_libraries(test_take_boundaries PRIVATE sonora_core Threads::Threads)
add_test(NAME take_boundaries COMMAND test_take_boundaries)

# The round trip measured through drivers/fake's loopback cable (ADR-0019):
# the probe's figure to the frame, through the monitored-input path with and
# without PDC, no allocation in process(), and takes compensated by it.
# The click and the count-off (ADR-0020): beats on their frames through a
# locate and a loop, the count-off's length, the take it holds, nothing of
# either in the file, no allocation in process().
add_executable(test_click tests/test_click.cpp)
target_link_libraries(test_click PRIVATE sonora_core)
add_test(NAME click COMMAND test_click)
add_executable(test_click_strip tests/test_click_strip.cpp)
target_link_libraries(test_click_strip PRIVATE sonora_core)
add_test(NAME click_strip COMMAND test_click_strip)

add_executable(test_latency_probe tests/test_latency_probe.cpp)
target_link_libraries(test_latency_probe PRIVATE sonora_core sonora_backend_fake)
add_test(NAME latency_probe COMMAND test_latency_probe)

# Takes and the click under the plan's compensation (ADR-0019, update
# 2026-12-03): takes placed by L plus PDC, the click heard with the mix.
add_executable(test_take_pdc tests/test_take_pdc.cpp)
target_link_libraries(test_take_pdc PRIVATE sonora_core)
add_test(NAME take_pdc COMMAND test_take_pdc)
# ADR-0391: a stereo track's two inputs on its ring, in its file, heard and
# metered; whole frames under an overrun, wraps in frames, no heap.
add_executable(test_stereo_capture tests/test_stereo_capture.cpp)
target_link_libraries(test_stereo_capture PRIVATE sonora_core)
add_test(NAME stereo_capture COMMAND test_stereo_capture)
# ADR-0394: the monitor section and low latency monitoring.
add_executable(test_monitor_section tests/test_monitor_section.cpp)
target_link_libraries(test_monitor_section PRIVATE sonora_core)
add_test(NAME monitor_section COMMAND test_monitor_section)
add_executable(test_direct_monitor tests/test_direct_monitor.cpp)
target_link_libraries(test_direct_monitor PRIVATE sonora_core)
add_test(NAME direct_monitor COMMAND test_direct_monitor)
# ADR-0024 section 4 as amended: a soloed return without its sources' dry sound.
add_executable(test_solo_routes tests/test_solo_routes.cpp)
target_link_libraries(test_solo_routes PRIVATE sonora_core)
add_test(NAME solo_routes COMMAND test_solo_routes)
add_executable(test_click_pdc tests/test_click_pdc.cpp)
target_link_libraries(test_click_pdc PRIVATE sonora_core)
add_test(NAME click_pdc COMMAND test_click_pdc)

# Punch points inside a block (timeline-model.md, "Punch in"): capture opened
# and closed at the frame, Auto monitoring crossfaded at the punch points,
# every other monitor switch ramped.
add_executable(test_punch_points tests/test_punch_points.cpp)
target_link_libraries(test_punch_points PRIVATE sonora_core)
add_test(NAME punch_points COMMAND test_punch_points)
# Wall-clock deadline (a poll with a timeout): alone under `ctest -j`, and
# one at a time under the sanitizers (tools/local-ci.sh, label timing),
# where it flaked beside the other tests (2026-11-07).
set_tests_properties(punch_points PROPERTIES RUN_SERIAL TRUE)
set_property(TEST punch_points APPEND PROPERTY LABELS timing)

# The loop preview's voice (ADR-0260): plays, ramps, ends, is replaced,
# stops for a take, and process() touches no heap while it sounds.
add_executable(test_loop_preview_voice tests/test_loop_preview_voice.cpp)
target_link_libraries(test_loop_preview_voice PRIVATE sonora_core)
add_test(NAME loop_preview_voice COMMAND test_loop_preview_voice)

add_executable(test_heap_counter tests/test_heap_counter.cpp)
target_link_libraries(test_heap_counter PRIVATE sonora_core)
add_test(NAME heap_counter COMMAND test_heap_counter)

# The loudness monitor tap on the audio thread (ADR-0354): no heap in
# process() with it off or on; RTSan's job catches a lock or allocation.
add_executable(test_monitor_tap_rt tests/test_monitor_tap_rt.cpp)
target_link_libraries(test_monitor_tap_rt PRIVATE sonora_core)
add_test(NAME engine_monitor_tap_rt COMMAND test_monitor_tap_rt)

# The Reference view's tap (ADR-0419): many strips in one aligned chunk, a
# full ring, a table change, graph workers, and no heap in process().
add_executable(test_balance_tap_rt tests/test_balance_tap_rt.cpp)
target_link_libraries(test_balance_tap_rt PRIVATE sonora_core Threads::Threads)
add_test(NAME engine_balance_tap_rt COMMAND test_balance_tap_rt)

# Loop record (ADR-0016): one file per track through every wrap, each wrap
# marked in band and kept in the take's wrap list, a lost one keeping its
# place, the pass cap, the short-loop refusals, playback across the wrap.
add_executable(test_loop_record tests/test_loop_record.cpp)
target_link_libraries(test_loop_record PRIVATE sonora_core)
add_test(NAME loop_record COMMAND test_loop_record)

# Loop playback while not recording: the wrap at the sample, a loop shorter
# than the reader's window or longer than its pool, a new range gated on
# its start's residency, and takes that do not wrap or give the hold back.
add_executable(test_loop_playback tests/test_loop_playback.cpp)
target_link_libraries(test_loop_playback PRIVATE sonora_core)
add_test(NAME loop_playback COMMAND test_loop_playback)
add_executable(test_varispeed tests/test_varispeed.cpp)
target_link_libraries(test_varispeed PRIVATE sonora_core)
add_test(NAME varispeed COMMAND test_varispeed)

# Read automation (ADR-0027): the lane value, playback on the timeline grid,
# block-split invariance, a locate mid-ramp, a loop wrap, Off and pan, and no
# allocation.
add_executable(test_automation tests/test_automation.cpp)
target_link_libraries(test_automation PRIVATE sonora_core)
add_test(NAME automation COMMAND test_automation)

# Volume automation relative to the fader (ADR-0373): the fader shifts the
# ride, empty lane = fader, ends held, Off, Touch/Trim/Write writes, and the
# live roll nulls against a bounce in fixed blocks.
add_executable(test_automation_relative tests/test_automation_relative.cpp)
target_link_libraries(test_automation_relative PRIVATE sonora_core)
add_test(NAME automation_relative COMMAND test_automation_relative)

# The Master's volume lane and a track's mute lane (ADR-0027 �10): an
# offset on the fader on the grid, a declicked mute step, no heap.
add_executable(test_automation_strips tests/test_automation_strips.cpp)
target_link_libraries(test_automation_strips PRIVATE sonora_core)
add_test(NAME automation_strips COMMAND test_automation_strips)

# An aux return's and the Master's rides (ADR-0027 �10): Touch, Latch and
# Write through the ride ring, keyed by strip; a full ring is an overrun.
add_executable(test_strip_rides tests/test_strip_rides.cpp)
target_link_libraries(test_strip_rides PRIVATE sonora_core)
add_test(NAME strip_rides COMMAND test_strip_rides)

# The AutoMatch time changed while the engine runs (ADR-0233): the glide
# length follows the accepted time, a refusal keeps the old one, no heap.
add_executable(test_automatch_live tests/test_automatch_live.cpp)
target_link_libraries(test_automatch_live PRIVATE sonora_core)
add_test(NAME automatch_live COMMAND test_automatch_live)

# Region fades through process(): every shape in and out, the same output
# however the roll is cut into blocks, a locate into a fade, a loop wrapping
# from a fade out into a fade in, with no allocation in process().
add_executable(test_region_fades tests/test_region_fades.cpp)
target_link_libraries(test_region_fades PRIVATE sonora_core)
add_test(NAME region_fades COMMAND test_region_fades)

# Crossfades through process(): pre, post and centred, every shape, the same
# output however the roll is cut into blocks, a locate into a crossfade, a
# loop wrapping into and out of one, with no allocation in process().
add_executable(test_crossfades tests/test_crossfades.cpp)
target_link_libraries(test_crossfades PRIVATE sonora_core)
add_test(NAME crossfades COMMAND test_crossfades)

# A loop take's passes from its wraps (ADR-0016 §5): lost wraps and a wrap
# list that stops early or is missing derived from the loop length, and
# recovery reading a take's file and list.
add_executable(test_loop_passes tests/test_loop_passes.cpp)
target_link_libraries(test_loop_passes PRIVATE sonora_core)
add_test(NAME loop_passes COMMAND test_loop_passes)

# Post-roll: a roll stops at its end frame, at the sample, never during a
# take, with no allocation in process().
add_executable(test_roll_end tests/test_roll_end.cpp)
target_link_libraries(test_roll_end PRIVATE sonora_core)
add_test(NAME roll_end COMMAND test_roll_end)

# ADR-0012 checklist 5: plugin parameter changes from the control thread to
# the InsertChain node that names their store, the backend's callback_ns as
# the runner's clock, and the runner's block size gating the callback.
add_executable(test_plugin_params tests/test_plugin_params.cpp)
target_link_libraries(test_plugin_params PRIVATE sonora_core)
add_test(NAME plugin_params COMMAND test_plugin_params)

# ADR-0027 §5: plugin parameter lanes on an InsertChain node, evaluated once
# per callback and handed to the chain as parameter changes.
add_executable(test_plugin_automation tests/test_plugin_automation.cpp)
target_link_libraries(test_plugin_automation PRIVATE sonora_core)
add_test(NAME plugin_automation COMMAND test_plugin_automation)

# PluginChainRunner's own cases, no host: a node with no node state is
# silence, a chain wider than stereo is silence, a mono chain fills both
# sides.
add_executable(test_plugin_chain_runner tests/test_plugin_chain_runner.cpp)
target_link_libraries(test_plugin_chain_runner PRIVATE sonora_core)
add_test(NAME plugin_chain_runner COMMAND test_plugin_chain_runner)

# ADR-0058 §2: a keyed node's key reaches the region's last planes through
# the runner; a keyed node on an unkeyed slot is a shape fault, not unkeyed.
add_executable(test_keyed_chain_runner tests/test_keyed_chain_runner.cpp)
target_link_libraries(test_keyed_chain_runner PRIVATE sonora_core)
add_test(NAME keyed_chain_runner COMMAND test_keyed_chain_runner)

# Session::process() running real hosts through PluginChainRunner (ADR-0012
# checklist 4, the DAW 5 exit check against real plugins): tracks behind LV2
# and VST3 chains, Debian's and in-tree, land sample-aligned at the bus with
# a dry track; a 2048-frame chain among them; a host that stops answering
# costs its own track and never the callback. Built where the host is
# (tools/build-plugins.sh, CI's plugins job).
if(TARGET sonora-plugin-host)
  add_executable(test_session_plugins tests/test_session_plugins.cpp)
  # common/platform for the test's own probe and wait, not through the core.
  target_link_libraries(test_session_plugins PRIVATE sonora_core sonora_plugin_client sonora_platform)
  add_dependencies(test_session_plugins sonora-plugin-host sonora_test_lv2)
  set(_sp $<TARGET_FILE:test_session_plugins> --host $<TARGET_FILE:sonora-plugin-host>
          --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2)
  set(_sp_tests)
  foreach(scenario aligned_lv2 aligned_2048 aligned_stereo stall params)
    add_test(NAME session_plugins_${scenario} COMMAND ${_sp} --scenario ${scenario})
    list(APPEND _sp_tests session_plugins_${scenario})
  endforeach()
  if(VST3SDK_INCLUDE_DIR)
    add_test(NAME session_plugins_aligned_vst3 COMMAND ${_sp} --scenario aligned_vst3)
    list(APPEND _sp_tests session_plugins_aligned_vst3)
  endif()
  set_tests_properties(${_sp_tests} PROPERTIES LABELS "plugins;timing" RUN_SERIAL TRUE)
  if(SONORA_PLUGIN_TESTS_ALLOW_SKIP)
    set_tests_properties(${_sp_tests} PROPERTIES SKIP_RETURN_CODE 77)
  endif()
endif()

# Take safety (BACKLOG DAW 1): the disk thread checkpoints open takes on a
# schedule, and a take survives kill -9 of the recording process. The kill
# needs fork (ADR-0008 V3: OS-specific tests live in tests/posix).
add_executable(test_take_checkpoint tests/test_take_checkpoint.cpp)
target_link_libraries(test_take_checkpoint PRIVATE sonora_core Threads::Threads)
add_test(NAME take_checkpoint COMMAND test_take_checkpoint)
# Its first case holds a real fdatasync to the ring's depth: alone, so the
# other tests' writes under `ctest -j` do not queue in front of it.
set_tests_properties(take_checkpoint PROPERTIES RUN_SERIAL TRUE LABELS timing)
if(UNIX)
  add_executable(test_take_kill tests/posix/test_take_kill.cpp)
  target_link_libraries(test_take_kill PRIVATE sonora_core sonora_audiofile Threads::Threads)
  add_test(NAME take_kill COMMAND test_take_kill)
  # Wall-clock deadline (a poll with a timeout): alone under `ctest -j`, and
  # one at a time under the sanitizers (tools/local-ci.sh, label timing),
  # where it flaked beside the other tests (2026-11-07).
  set_tests_properties(take_kill PROPERTIES RUN_SERIAL TRUE)
  set_property(TEST take_kill APPEND PROPERTY LABELS timing)
endif()
# engine.record.direct_io: the disk thread's write path and wake, measured by
# hand on the medium (brain/research/disk-write-path.md). Built with the
# tests so it cannot rot, never run by ctest. O_DIRECT is Linux's.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(measure_disk_write tests/posix/measure_disk_write.cpp)
  target_link_libraries(measure_disk_write PRIVATE sonora_audiofile Threads::Threads)
endif()

# sonora-graph-bench (ADR-0218): Session::process() under 18 x 4 plugin
# chains at quantum 128. Here, not in engine/plugin_client: that module must
# not depend on core.
include(bench/bench.cmake)

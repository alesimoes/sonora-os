# The only module where engine/core and contracts/api meet. Also where the
# model meets the engine: the plan builder and its publisher (ADR-0007 §2,
# ADR-0009 §4).
add_library(sonora_control STATIC
  src/automation_writer.cpp
  src/automation_writer_strips.cpp
  src/session_commands.cpp
  src/playback_only_commands.cpp
  src/monitor_tap_commands.cpp
  src/monitor_tap_follower.cpp
  src/monitor_tap_publisher.cpp
  src/balance_analyser.cpp
  src/balance_commands.cpp
  src/balance_sources.cpp
  src/group_arm.cpp
  src/varispeed_command.cpp
  src/state_publisher.cpp
  src/dropout_log.cpp
  src/engine_control_server.cpp
  src/engine_control_server_clients.cpp
  src/engine_control_server_dispatch.cpp
  src/engine_control_server_document.cpp
  src/engine_control_server_follow.cpp
  src/engine_control_server_load.cpp
  src/engine_control_server_loop.cpp
  src/engine_control_server_plugins.cpp
  src/engine_control_server_refusals.cpp
  src/engine_control_server_render.cpp
  src/engine_control_server_save.cpp
  src/engine_control_server_snapshots.cpp
  src/engine_control_server_missing.cpp
  src/engine_control_server_balance.cpp
  src/engine_control_server_standing.cpp
  src/engine_control_server_tonematch.cpp
  src/engine_control_server_greet.cpp
  src/engine_control_server_bounce_inserts.cpp
  src/engine_control_strip_inserts.cpp
  src/bus_state_table.cpp
  src/engine_control_in_process.cpp
  src/control_socket_server.cpp
  src/plan_builder.cpp
  src/plan_builder_lanes.cpp
  src/plan_builder_strip_lanes.cpp
  src/plan_builder_convert.cpp
  src/plan_builder_regions.cpp
  src/edge_declick.cpp
  src/plan_builder_width.cpp
  src/plan_demand.cpp
  src/bus_order.cpp
  src/key_edges.cpp
  src/playback_controller.cpp
  src/playback_controller_mix.cpp
  src/playback_controller_track_mix.cpp
  src/revision_kind.cpp
  src/device_binding.cpp
  src/device_set_host.cpp
  src/device_set_control.cpp
  src/multi_device_backend.cpp
  src/closed_take.cpp
  src/orphan_offer.cpp
  src/media_references.cpp
  src/media_folder_disk.cpp
  src/unused_media_scan.cpp
  src/unused_media_service.cpp
  src/session_trash.cpp
  src/session_trash_manifest.cpp
  src/engine_control_server_media.cpp
  src/plugin_hosting.cpp
  src/plugin_hosting_editors.cpp
  src/plugin_hosting_faults.cpp
  src/plugin_hosting_poll.cpp
  src/plugin_hosting_probes.cpp
  src/plugin_hosting_reconfigure.cpp
  src/plugin_reconfigure.cpp
  src/plugin_hosting_show.cpp
  src/plugin_hosting_flush.cpp
  src/plugin_hosting_values.cpp
  src/plugin_editors.cpp
  src/plugin_hosting_state.cpp
  src/plugin_hosting_files.cpp
  src/engine_control_server_plugin_files.cpp
  src/plugin_insert_counts.cpp
  src/insert_latency.cpp
  src/monitor_section_commands.cpp
  src/late_plugins.cpp
  src/plugin_scanner.cpp
  src/plugin_scanner_catalog.cpp
  src/plugin_scanner_queue.cpp
  src/plugin_scanner_results.cpp
  src/plugin_scanner_state.cpp
  src/plugin_scanner_wine.cpp
  src/plugin_scan_files.cpp
  src/descriptor_hints.cpp
  src/insert_shape.cpp
  src/insert_width_refusal.cpp
  src/chain_width_walk.cpp
  src/descriptor_layout.cpp
  src/plugin_catalog_cache.cpp
  src/plugin_block_list.cpp
  src/factory_preset_reader.cpp
  src/session_saver.cpp
  src/autosave_rotation.cpp
  src/session_restore.cpp
  src/active_folder.cpp
  src/machine_latency.cpp
  src/engine_settings_store.cpp
  src/engine_settings_commands.cpp
  src/audio_device_commands.cpp
  src/audio_output_commands.cpp
  src/audio_loss.cpp
  src/loop_preview_commands.cpp
  src/loop_preview_service.cpp
  src/rate_switch_commands.cpp
  src/about_command.cpp
  src/latency_report_command.cpp
  src/stereo_commands.cpp
  src/plugin_graph_commands.cpp
  src/plugin_retry_command.cpp
  src/plugin_graphs.cpp
  src/switchable_backend.cpp
  src/output_names.cpp
  src/record_folder.cpp
  src/preset_store.cpp
  src/preset_step_commands.cpp
  src/consolidate.cpp
  src/bounce.cpp
  src/bounce_offline_loop.cpp
  src/bounce_range.cpp
  src/bounce_realtime.cpp
  src/bounce_dropouts.cpp
  src/bounce_sink.cpp
  src/bounce_lossy.cpp
  src/bounce_job.cpp
  src/bounce_source.cpp
  src/subset_render.cpp
  src/engine_control_server_subset_render.cpp
  src/bounce_offline_inserts.cpp
  src/bounce_render.cpp
  src/render_chain_runner.cpp
  src/render_hosting.cpp
  src/render_host_process.cpp
  src/stems.cpp
  src/stems_job.cpp
  src/stems_commands.cpp
  src/render_in_place.cpp
  src/render_in_place_document.cpp
  src/render_in_place_offline.cpp
  src/render_solo.cpp
  src/consolidate_job.cpp
  src/consolidate_batch.cpp
  src/consolidate_commands.cpp
  src/sample_edit.cpp
  src/sample_edit_parse.cpp
  src/sample_edit_pitch.cpp
  src/missing_source.cpp
  src/mix_planner.cpp
  src/mix_planner_common.cpp
  src/mix_planner_parallel.cpp
  src/mix_planner_space.cpp
  src/mix_planner_inserts.cpp
  src/mix_space.cpp
  src/mix_space_plan.cpp
  src/mix_space_styles.cpp
  src/ref_style.cpp
  src/mix_analysis_runner.cpp
  src/mix_assist_plan.cpp
  src/mix_assist_service.cpp
  src/mix_assist_commands.cpp
  src/mix_assist_guitar_rebuild.cpp
  src/agent_session.cpp
  src/agent_session_stage.cpp
  src/agent_session_hold.cpp
  src/agent_session_choice.cpp
  src/agent_session_history.cpp
  src/agent_param_limits.cpp
  src/agent_session_measure.cpp
  src/agent_measure.cpp
  src/agent_files.cpp
  src/agent_commands.cpp
  src/agent_session_state.cpp
  src/agent_track_commands.cpp
  src/agent_cmd.cpp
  src/agent_cmd_args.cpp
  src/agent_cmd_tracks.cpp
  src/agent_cmd_structure.cpp
  src/agent_cmd_regions.cpp
  src/agent_cmd_edit.cpp
  src/agent_import.cpp
  src/feature_extract.cpp
  src/space_measure.cpp
  src/server_client.cpp
  src/ltc_sync_control.cpp
)
target_include_directories(sonora_control PUBLIC include)
# common/platform for the control socket and the memfd (ADR-0008 P9): no
# socket or mapping code in this module itself. common/model is public: the
# plan builder and closed_take.h take a model::Document in their signatures.
# engine/plugin_client directly, its control-thread half only (the
# supervisor, PluginClient's control API): the edge ADR-0012's amendment of
# 2026-10-14 (change E) draws into the ADR-0007 graph. The RT half is
# reached only through engine/core's PluginChainRunner. common/json reads
# the probes' answers. common/session_files is what the saver thread writes
# a session folder with (ADR-0015 update of 2026-10-25).
target_link_libraries(sonora_control PUBLIC sonora_core sonora_api sonora_platform sonora_audiofile
  sonora_model sonora_session_files sonora_plugin_client sonora_plugin_probe_record sonora_plugin_host_control
  sonora_editor_service_hosted sonora_sync sonora_clock_domain sonora_spectral_match
  PRIVATE sonora_json sonora_version sonora_sha256)

# The saver thread (ADR-0015 §6, update of 2026-10-25): syncs only after a
# checkpoint while a take is open, cleanup after the transport stops.
if(UNIX)
  add_executable(test_session_saver tests/test_session_saver.cpp)
  target_include_directories(test_session_saver PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
  target_link_libraries(test_session_saver PRIVATE sonora_control sonora_sha256 Threads::Threads)
  add_test(NAME session_saver COMMAND test_session_saver)
  # Wall-clock deadline (a poll with a timeout): alone under `ctest -j`, and
  # one at a time under the sanitizers (tools/local-ci.sh, label timing),
  # where it flaked beside the other tests (2026-11-07).
  set_tests_properties(session_saver PROPERTIES RUN_SERIAL TRUE)
  set_property(TEST session_saver APPEND PROPERTY LABELS timing)
endif()

# Restore from autosave (ADR-0303): the newer-autosave choice, Revert to
# saved, the rotated copies, and a killed engine restored by the next one.
add_executable(test_autosave_restore tests/test_autosave_restore.cpp)
target_link_libraries(test_autosave_restore PRIVATE sonora_control sonora_backend_fake sonora_model)
add_test(NAME autosave_restore COMMAND test_autosave_restore)
# Bounded waits on the saver thread under the fake backend's real-time pace.
set_tests_properties(autosave_restore PROPERTIES RUN_SERIAL TRUE)
set_property(TEST autosave_restore APPEND PROPERTY LABELS timing)

# The dropout log: the audio thread's hand-off and the lines made of it.
add_executable(test_dropout_log tests/test_dropout_log.cpp)
target_link_libraries(test_dropout_log PRIVATE sonora_control Threads::Threads)
add_test(NAME dropout_log COMMAND test_dropout_log)

# The machine's round trip kept per device, rate and period (ADR-0019,
# update of 2026-10-26).
add_executable(test_machine_latency tests/test_machine_latency.cpp)
target_link_libraries(test_machine_latency PRIVATE sonora_control)
add_test(NAME machine_latency COMMAND test_machine_latency)

# The Preferences values (ADR-0204, protocol 71): kept between runs, refused
# at start with a reason, stored or refused whole, answered over the wire.
add_executable(test_engine_settings_store tests/engine_settings_store_test.cpp)
target_link_libraries(test_engine_settings_store PRIVATE sonora_control Threads::Threads)
add_test(NAME engine_settings_store COMMAND test_engine_settings_store)
# The audio device chosen while the engine runs (ADR-0248, protocol 78): a
# switch on drivers/fake, no device at start, refusals keeping the device,
# and list and select through the control server.
add_executable(test_audio_device_switch tests/test_audio_device_switch.cpp)
target_link_libraries(test_audio_device_switch PRIVATE sonora_control sonora_backend_fake Threads::Threads)
add_test(NAME audio_device_switch COMMAND test_audio_device_switch)
# The output device, and a lost stream opened again (ADR-0248 amendment).
add_executable(test_audio_output_and_loss tests/test_audio_output_and_loss.cpp)
target_link_libraries(test_audio_output_and_loss PRIVATE sonora_control sonora_backend_fake Threads::Threads)
add_test(NAME audio_output_and_loss COMMAND test_audio_output_and_loss)
# The loop preview (ADR-0260): decode, Varispeed, refusals in the
# contract's words, and the commands beside the capability on the server.
add_executable(test_loop_preview tests/test_loop_preview.cpp)
target_link_libraries(test_loop_preview PRIVATE sonora_control Threads::Threads)
add_test(NAME loop_preview COMMAND test_loop_preview)

# about.get on the control server (ADR-0343, protocol 112).
add_executable(test_about_command tests/test_about_command.cpp)
target_link_libraries(test_about_command PRIVATE sonora_control sonora_version Threads::Threads)
add_test(NAME about_command COMMAND test_about_command)

# latency.report on the control server (protocol 129).
add_executable(test_latency_report_command tests/test_latency_report_command.cpp)
target_link_libraries(test_latency_report_command PRIVATE sonora_control sonora_json Threads::Threads)
add_test(NAME latency_report_command COMMAND test_latency_report_command)

# mix.render_subset on the control server (plan finisher.role_rack G1).
add_executable(test_subset_render_command tests/test_subset_render_command.cpp)
target_link_libraries(test_subset_render_command PRIVATE sonora_control Threads::Threads)
add_test(NAME subset_render_command COMMAND test_subset_render_command)

# engine.rate.switch on the control server (ADR-0270, protocol 92).
add_executable(test_rate_switch_commands tests/test_rate_switch_commands.cpp)
target_link_libraries(test_rate_switch_commands PRIVATE sonora_control Threads::Threads)
add_test(NAME rate_switch_commands COMMAND test_rate_switch_commands)
# LTC sync through the server (ADR-0124 amendment of 2026-11-15, protocol
# 79): sync.ltc.set's refusals held in the LtcSync event, the tap's input
# chosen, synthetic LTC locked, off releasing it. Waits on events, bounded
# by the signal pushed.
add_executable(test_ltc_sync_control tests/ltc_sync_control_test.cpp)
target_link_libraries(test_ltc_sync_control PRIVATE sonora_control Threads::Threads)
add_test(NAME ltc_sync_control COMMAND test_ltc_sync_control)

# A plugin editor's live graphs on the control thread (ADR-0272): the
# spectrum from the telemetry rings, the watch flag, the GR history.
add_executable(test_plugin_graphs tests/test_plugin_graphs.cpp)
target_link_libraries(test_plugin_graphs PRIVATE sonora_control)
add_test(NAME plugin_graphs COMMAND test_plugin_graphs)
# The default record folder (ADR-0204 amendment of 2026-11-15, protocol 76):
# checked on the control thread, kept, and where a new session records.
add_executable(test_record_folder tests/record_folder_test.cpp)
target_link_libraries(test_record_folder PRIVATE sonora_control sonora_model Threads::Threads)
add_test(NAME record_folder COMMAND test_record_folder)
# Held but not in use (unusable at start, --sessions): said, and followed.
add_executable(test_record_folder_fallback tests/record_folder_fallback_test.cpp)
target_link_libraries(test_record_folder_fallback PRIVATE sonora_control sonora_model Threads::Threads)
add_test(NAME record_folder_fallback COMMAND test_record_folder_fallback)

# The user preset store (ADR-0029 slice 4): layout, names, hashes checked at
# load, newer and hostile sidecars, shared blobs through cleanup, a missing
# plugin's presets kept. setenv for the XDG folder, so POSIX's.
if(UNIX)
  add_executable(test_preset_store tests/test_preset_store.cpp)
  target_link_libraries(test_preset_store PRIVATE sonora_control sonora_plugin_host_control sonora_sha256)
  add_test(NAME preset_store COMMAND test_preset_store)
endif()

# Here rather than in engine/core because it also drives the session through
# the installed commands, and control may link core but not the reverse.
add_executable(test_takes tests/test_takes.cpp)
target_link_libraries(test_takes PRIVATE sonora_control)
add_test(NAME takes COMMAND test_takes)

# ADR-0271: a new document has one track per input, not one per engine track.
add_executable(test_track_capacity_document tests/test_track_capacity_document.cpp)
target_link_libraries(test_track_capacity_document PRIVATE sonora_control)
add_test(NAME track_capacity_document COMMAND test_track_capacity_document)

# The active session folder (ADR-0018 §1): entering one refused during a
# take or a close and on a busy lock, recovery on entry, the next take in
# the folder entered. Uses the folder lock, so POSIX's.
if(UNIX)
  add_executable(test_active_folder tests/test_active_folder.cpp)
  target_link_libraries(test_active_folder PRIVATE sonora_control)
  add_test(NAME active_folder COMMAND test_active_folder)
  # A new session is Master only; a track made later records into its slot.
  add_executable(test_empty_session tests/test_empty_session.cpp)
  target_link_libraries(test_empty_session PRIVATE sonora_control)
  add_test(NAME empty_session COMMAND test_empty_session)
endif()

# Consolidate's engine half (ADR-0031 §6): the rendered range, its file
# names, cancel, and the one compound. POSIX's: it records a take to refuse.
if(UNIX)
  add_executable(test_consolidate tests/test_consolidate.cpp)
  target_link_libraries(test_consolidate PRIVATE sonora_control)
  add_test(NAME consolidate COMMAND test_consolidate)
  add_executable(test_consolidate_batch tests/test_consolidate_batch.cpp)
  target_link_libraries(test_consolidate_batch PRIVATE sonora_control Threads::Threads)
  add_test(NAME consolidate_batch COMMAND test_consolidate_batch)
endif()

# Sample editing (ADR-0052): the processes, the copy that leaves the take alone,
# one compound, one undo step.
if(UNIX)
  add_executable(test_sample_edit tests/test_sample_edit.cpp)
  target_link_libraries(test_sample_edit PRIVATE sonora_control)
  add_test(NAME sample_edit COMMAND test_sample_edit)
endif()

# Bounce Mix's engine half (ui.mixer.bounce): the offline file is the mix,
# real time records the master through the tap, normalise, cancel. POSIX's.
if(UNIX)
  add_executable(test_bounce tests/test_bounce.cpp)
  target_link_libraries(test_bounce PRIVATE sonora_control Threads::Threads)
  add_test(NAME bounce COMMAND test_bounce)
  # An aux return's volume lane offline and live, sample for sample
  # (ADR-0027 §10).
  add_executable(test_bounce_strip_automation tests/test_bounce_strip_automation.cpp)
  target_link_libraries(test_bounce_strip_automation PRIVATE sonora_control)
  add_test(NAME bounce_strip_automation COMMAND test_bounce_strip_automation)
  # A late return's Mute lane is read where its Volume lane is (ADR-0027 §10).
  add_executable(test_bounce_strip_latency tests/test_bounce_strip_latency.cpp)
  target_link_libraries(test_bounce_strip_latency PRIVATE sonora_control Threads::Threads)
  add_test(NAME bounce_strip_latency COMMAND test_bounce_strip_latency)
  # Alone under `ctest -j`: its 10 s roll is driven at about 3.5 times real
  # time into a tap that holds 2 s, so a worker starved for ~0.6 s by the
  # other tests overruns it (2 of 25 runs beside the native renders).
  set_tests_properties(bounce PROPERTIES RUN_SERIAL TRUE LABELS timing)

  # Bounce of a range (ADR-0302): a cut of the whole bounce whatever the
  # warm-up, the tail, the name stamp, stems, missing sources, and the tap
  # that records from the start. Serial for its real-time roll, as bounce.
  # ADR-0306: a real-time bounce reports its dropouts.
  add_executable(test_bounce_dropouts tests/test_bounce_dropouts.cpp)
  target_link_libraries(test_bounce_dropouts PRIVATE sonora_control Threads::Threads)
  add_test(NAME bounce_dropouts COMMAND test_bounce_dropouts)

  add_executable(test_bounce_range tests/test_bounce_range.cpp)
  target_link_libraries(test_bounce_range PRIVATE sonora_control Threads::Threads)
  target_include_directories(test_bounce_range PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  add_test(NAME bounce_range COMMAND test_bounce_range)
  set_tests_properties(bounce_range PROPERTIES RUN_SERIAL TRUE LABELS timing)

  # Plan engine.bounce_realtime_lead (ADR-0384): a real-time bounce under
  # delay compensation lands every frame where offline does, tail included.
  add_executable(test_bounce_realtime_lead tests/test_bounce_realtime_lead.cpp)
  target_link_libraries(test_bounce_realtime_lead PRIVATE sonora_control Threads::Threads)
  add_test(NAME bounce_realtime_lead COMMAND test_bounce_realtime_lead)
  set_tests_properties(bounce_realtime_lead PROPERTIES RUN_SERIAL TRUE LABELS timing)

  # Offline bounce of a session left in Loop Playback (2026-11-22 hang).
  add_executable(test_bounce_loop tests/test_bounce_loop.cpp)
  target_link_libraries(test_bounce_loop PRIVATE sonora_control Threads::Threads)
  target_include_directories(test_bounce_loop PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  add_test(NAME bounce_loop COMMAND test_bounce_loop)
  set_tests_properties(bounce_loop PROPERTIES RUN_SERIAL TRUE LABELS timing)

  # Offline bounce with plug-in inserts (ADR-0305) against in-process render
  # hosts on a fake clock: PDC alignment, a slow plug-in, determinism, and
  # the aborts (hang, crash, latency change) that name the plug-in.
  add_executable(test_bounce_offline_inserts tests/test_bounce_offline_inserts.cpp)
  target_link_libraries(test_bounce_offline_inserts PRIVATE sonora_control Threads::Threads)
  add_test(NAME bounce_offline_inserts COMMAND test_bounce_offline_inserts)

  # Freeze and Commit rendered offline (ADR-0051, amendment 1), on the same
  # fake hosts: a chain slower than real time still prints whole, a widened
  # mono track commits to a stereo one, a cancel or a hang leaves no file.
  add_executable(test_render_in_place_offline tests/test_render_in_place_offline.cpp)
  target_link_libraries(test_render_in_place_offline PRIVATE sonora_control Threads::Threads)
  add_test(NAME render_in_place_offline COMMAND test_render_in_place_offline)

  # Opus and Ogg bounces (ADR-0182): an Ogg stream from the render, or, in a
  # build without the codec, a refusal that names it and writes nothing.
  add_executable(test_bounce_lossy tests/test_bounce_lossy.cpp)
  target_link_libraries(test_bounce_lossy PRIVATE sonora_control Threads::Threads)
  add_test(NAME bounce_lossy COMMAND test_bounce_lossy)

  # Export Stems (ADR-0085): the plan, the file names, the refusals, and no
  # folder left by a cancel or a failure; the passes are a fake renderer.
  add_executable(test_stems tests/test_stems.cpp)
  target_link_libraries(test_stems PRIVATE sonora_control Threads::Threads)
  add_test(NAME stems COMMAND test_stems)
  # The null test: the stems summed are the full bounce within 1 LSB at 24
  # bit. Alone under `ctest -j`, as bounce: seven offline passes through the
  # disk reader, which retries when it is starved.
  add_executable(test_stems_sum tests/test_stems_sum.cpp)
  target_link_libraries(test_stems_sum PRIVATE sonora_control Threads::Threads)
  add_test(NAME stems_sum COMMAND test_stems_sum)
  set_tests_properties(stems_sum PROPERTIES RUN_SERIAL TRUE LABELS timing)

  # Bounce sources (ADR-0263): the plan on a snapshot, the renders on a real
  # session. Alone under `ctest -j`, as stems_sum: several offline passes.
  add_executable(test_bounce_source tests/test_bounce_source.cpp)
  target_link_libraries(test_bounce_source PRIVATE sonora_control Threads::Threads)
  add_test(NAME bounce_source COMMAND test_bounce_source)
  set_tests_properties(bounce_source PROPERTIES RUN_SERIAL TRUE LABELS timing)

  # tap=prefader (ADR-0315): one track before its fader, for Mix Balance.
  # Offline passes on a real session: serial and `timing`, as bounce_source.
  add_executable(test_bounce_prefader tests/test_bounce_prefader.cpp)
  target_link_libraries(test_bounce_prefader PRIVATE sonora_control Threads::Threads)
  add_test(NAME bounce_prefader COMMAND test_bounce_prefader)
  set_tests_properties(bounce_prefader PROPERTIES RUN_SERIAL TRUE LABELS timing)

  # The strip filters in an offline bounce (ADR-0371): the bank the live
  # chain runs, to -120 dBFS. Offline passes: serial and `timing`, as
  # bounce_prefader.
  add_executable(test_bounce_filters tests/test_bounce_filters.cpp)
  target_link_libraries(test_bounce_filters PRIVATE sonora_control Threads::Threads)
  add_test(NAME bounce_filters COMMAND test_bounce_filters)
  set_tests_properties(bounce_filters PROPERTIES RUN_SERIAL TRUE LABELS timing)

  # The subset and solo render copies (plan finisher.role_rack G1): every
  # track selected is the mix bit for bit. Offline passes: serial and
  # `timing`, as bounce_filters.
  add_executable(test_subset_render tests/test_subset_render.cpp)
  target_link_libraries(test_subset_render PRIVATE sonora_control Threads::Threads)
  add_test(NAME subset_render COMMAND test_subset_render)
  set_tests_properties(subset_render PROPERTIES RUN_SERIAL TRUE LABELS timing)

  # Real time ignores a snapshot's solo flags (ADR-0263): why a source is
  # offline only. Drives a live session, so serial and `timing`, as bounce.
  add_executable(test_bounce_source_rt tests/test_bounce_source_rt.cpp)
  target_link_libraries(test_bounce_source_rt PRIVATE sonora_control Threads::Threads)
  add_test(NAME bounce_source_rt COMMAND test_bounce_source_rt)
  set_tests_properties(bounce_source_rt PROPERTIES RUN_SERIAL TRUE LABELS timing)

  # Track Freeze, Commit and Process Selection (ADR-0051): the print through
  # a chain with a declared latency, to the sample.
  add_executable(test_render_in_place tests/test_render_in_place.cpp)
  target_link_libraries(test_render_in_place PRIVATE sonora_control Threads::Threads)
  add_test(NAME render_in_place COMMAND test_render_in_place)
  # Wall-clock deadline (a poll with a timeout): alone under `ctest -j`, and
  # one at a time under the sanitizers (tools/local-ci.sh, label timing),
  # where it flaked beside the other tests (2026-11-07).
  set_tests_properties(render_in_place PROPERTIES RUN_SERIAL TRUE)
  set_property(TEST render_in_place APPEND PROPERTY LABELS timing)

  # Process Selection through one insert (ADR-0087 §4): the other inserts
  # silenced by a render-scoped override, lifted on every exit.
  add_executable(test_render_solo tests/test_render_solo.cpp)
  target_link_libraries(test_render_solo PRIVATE sonora_control Threads::Threads)
  add_test(NAME render_solo COMMAND test_render_solo)
  # The same real-time roll and wall-clock deadlines as render_in_place.
  set_tests_properties(render_solo PROPERTIES RUN_SERIAL TRUE)
  set_property(TEST render_solo APPEND PROPERTY LABELS timing)
endif()

# Side-chain key edges (ADR-0058 items 2, 3): the plan's key edge from the
# bus's AuxSum, PDC over it, a missing bus as a silent key, a key loop
# refused, and signal and key sample-aligned through Session::process().
add_executable(test_key_edges tests/test_key_edges.cpp)
target_link_libraries(test_key_edges PRIVATE sonora_control)
add_test(NAME key_edges COMMAND test_key_edges)

# The plan's strip and send lanes (ADR-0027 §10): counts, keys, the
# Master's row, broken lanes left out.
add_executable(test_plan_builder_strip_lanes tests/test_plan_builder_strip_lanes.cpp)
target_link_libraries(test_plan_builder_strip_lanes PRIVATE sonora_control)
add_test(NAME plan_builder_strip_lanes COMMAND test_plan_builder_strip_lanes)

# A strip's rides as the pass's EditAutomation on its strip key.
add_executable(test_strip_ride_edits tests/test_strip_rides.cpp)
target_link_libraries(test_strip_ride_edits PRIVATE sonora_control)
add_test(NAME strip_ride_edits COMMAND test_strip_ride_edits)

# Aux and Master insert chains in the plan, the bus rows (ADR-0244).
add_executable(test_strip_chain_plan tests/test_strip_chain_plan.cpp)
target_link_libraries(test_strip_chain_plan PRIVATE sonora_control)
add_test(NAME strip_chain_plan COMMAND test_strip_chain_plan)

# A closed take as one compound; a bad file costs one track (ADR-0009
# update 2026-10-14, item 8).
add_executable(test_closed_take tests/test_closed_take.cpp)
target_link_libraries(test_closed_take PRIVATE sonora_control)
add_test(NAME closed_take COMMAND test_closed_take)

# ADR-0391: a stereo track's take from the document's input pair to one
# two-channel clip on its playlist, punched and recovered included.
add_executable(test_stereo_take tests/test_stereo_take.cpp)
target_link_libraries(test_stereo_take PRIVATE sonora_control)
add_test(NAME stereo_take COMMAND test_stereo_take)

# A loop take into the document (ADR-0016 §3, §5): its passes on playlists,
# the crossfades it has the handle for, lost wraps placed by loop length,
# the pass cap, and the record commands' loop and punch refusal.
add_executable(test_loop_take tests/test_loop_take.cpp)
target_link_libraries(test_loop_take PRIVATE sonora_control)
add_test(NAME loop_take COMMAND test_loop_take)

# A loop take whose window opened late on a track: the take's pass numbers
# kept, and nothing placed past the pass cap (ADR-0141). Same rig.
add_executable(test_loop_take_late tests/test_loop_take_late.cpp)
target_link_libraries(test_loop_take_late PRIVATE sonora_control)
add_test(NAME loop_take_late COMMAND test_loop_take_late)

# The handlers on a real Session (moved here from ui/keymap's test in M4).
add_executable(test_session_commands tests/test_session_commands.cpp)
target_link_libraries(test_session_commands PRIVATE sonora_control)
add_test(NAME session_commands COMMAND test_session_commands)

# The loudness monitor tap's commands and its following of the document
# (ADR-0354).
add_executable(test_monitor_tap_follower tests/test_monitor_tap_follower.cpp)
target_link_libraries(test_monitor_tap_follower PRIVATE sonora_control)
add_test(NAME control_monitor_tap_follower COMMAND test_monitor_tap_follower)

# The Reference view's analyser, commands and messages (ADR-0419): fed
# through a tap of its own, and once through the server.
add_executable(test_balance_analysis tests/test_balance_analysis.cpp)
target_link_libraries(test_balance_analysis PRIVATE sonora_control Threads::Threads)
add_test(NAME control_balance_analysis COMMAND test_balance_analysis)

# The plan's name for it (engine_balance_sources); the label is the module's.
add_executable(test_balance_sources tests/test_balance_sources.cpp)
target_link_libraries(test_balance_sources PRIVATE sonora_control Threads::Threads)
add_test(NAME control_balance_sources COMMAND test_balance_sources)

add_executable(test_group_arm_overlap tests/test_group_arm_overlap.cpp)
target_link_libraries(test_group_arm_overlap PRIVATE sonora_control)
target_include_directories(test_group_arm_overlap PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
add_test(NAME group_arm_overlap COMMAND test_group_arm_overlap)

add_executable(test_varispeed_control tests/test_varispeed_control.cpp)
target_link_libraries(test_varispeed_control PRIVATE sonora_control)
add_test(NAME varispeed_control COMMAND test_varispeed_control)

# The control API end to end on the real engine: the conformance suite on
# InProcessEngine over drivers/fake (a test-only edge, as engine/core's
# test_record_fake has), the publisher's pacing, and FakeEngine's command
# list checked against the handlers this build installs.
add_executable(test_control tests/test_control.cpp)
target_link_libraries(test_control PRIVATE
  sonora_control sonora_backend_fake sonora_api_conformance sonora_api_fake sonora_model)
add_test(NAME control COMMAND test_control)
# Wall-clock deadline (a poll with a timeout): alone under `ctest -j`, and
# one at a time under the sanitizers (tools/local-ci.sh, label timing),
# where it flaked beside the other tests (2026-11-07).
set_tests_properties(control PROPERTIES RUN_SERIAL TRUE)
set_property(TEST control APPEND PROPERTY LABELS timing)

# Process Selection With through the real server (ADR-0087): Hello's
# capability, insert= for process_selection only and into the plan; with a
# real host (below), the print through one insert with the solo seam set.
add_executable(test_control_process_with tests/test_control_process_with.cpp)
target_link_libraries(test_control_process_with PRIVATE sonora_control sonora_backend_fake)
add_test(NAME control_process_with COMMAND test_control_process_with)
# drivers/fake's real-time thread: alone under `ctest -j`, as control is.
set_tests_properties(control_process_with PROPERTIES RUN_SERIAL TRUE)
set_property(TEST control_process_with APPEND PROPERTY LABELS timing)

# The server on a socket (M7), driven by raw platform channels rather than
# ui/client, so this module's test needs nothing above it: several
# clients, a client gone mid-take, malformed frames refused, the state
# block arriving read-only.
if(UNIX)
  add_executable(test_control_socket tests/test_control_socket.cpp)
  target_link_libraries(test_control_socket PRIVATE sonora_control sonora_backend_fake)
  add_test(NAME control_socket COMMAND test_control_socket)
  # Wall-clock deadline (a poll with a timeout): alone under `ctest -j`, and
  # one at a time under the sanitizers (tools/local-ci.sh, label timing),
  # where it flaked beside the other tests (2026-11-07).
  set_tests_properties(control_socket PROPERTIES RUN_SERIAL TRUE)
  set_property(TEST control_socket APPEND PROPERTY LABELS timing)
endif()

# The plugin scan worker and its cache (ADR-0012, amendment of 2026-10-19),
# against a fake host that answers --version, --list and --probe from a
# world file: no plugin SDK needed, so it runs in every build.
if(UNIX)
  add_executable(fake_plugin_host tests/fake_plugin_host.cpp)
  target_link_libraries(fake_plugin_host PRIVATE sonora_plugin_probe_record sonora_plugin_host_control)
  add_executable(test_plugin_scanner tests/test_plugin_scanner.cpp)
  target_link_libraries(test_plugin_scanner PRIVATE sonora_control Threads::Threads)
  add_dependencies(test_plugin_scanner fake_plugin_host)
  add_test(NAME plugin_scanner COMMAND test_plugin_scanner --host $<TARGET_FILE:fake_plugin_host>)
  # Wall-clock deadline (a poll with a timeout): alone under `ctest -j`, and
  # one at a time under the sanitizers (tools/local-ci.sh, label timing),
  # where it flaked beside the other tests (2026-11-07).
  set_tests_properties(plugin_scanner PROPERTIES RUN_SERIAL TRUE)
  set_property(TEST plugin_scanner APPEND PROPERTY LABELS timing)
  # What a failed read of a child's answer is, and a cache that recorded one
  # as a plug-in's fault (2026-11-19); plugin.retry's forget.
  add_executable(test_plugin_scan_stale tests/test_plugin_scan_stale.cpp)
  target_link_libraries(test_plugin_scan_stale PRIVATE sonora_control Threads::Threads)
  add_dependencies(test_plugin_scan_stale fake_plugin_host)
  add_test(NAME plugin_scanner_stale COMMAND test_plugin_scan_stale --host $<TARGET_FILE:fake_plugin_host>)
  set_tests_properties(plugin_scanner_stale PROPERTIES RUN_SERIAL TRUE)
  set_property(TEST plugin_scanner_stale APPEND PROPERTY LABELS timing)
  # The catalog through the control server: item 6's resolution, the
  # catalog sent, plugin.rescan refused during a take.
  # native.editors: the descriptor hints of a Sonora bundle into the catalog,
  # and the telemetry frame built from the catalog's declaration (ADR-0057).
  # ADR-0367: the widen hint, the refusal at the slot's width, the report.
  add_executable(test_insert_width tests/test_insert_width.cpp)
  target_link_libraries(test_insert_width PRIVATE sonora_control)
  add_test(NAME insert_width COMMAND test_insert_width)
  add_executable(test_descriptor_hints tests/test_descriptor_hints.cpp)
  target_link_libraries(test_descriptor_hints PRIVATE sonora_control)
  add_test(NAME descriptor_hints COMMAND test_descriptor_hints)
  # The banded panel layout hint (ADR-0308): parsed, or dropped alone.
  add_executable(test_descriptor_layout tests/test_descriptor_layout.cpp)
  target_link_libraries(test_descriptor_layout PRIVATE sonora_control sonora_api_fake)
  add_test(NAME descriptor_layout COMMAND test_descriptor_layout)
  # ADR-0345: the trim layout and the file slots of a descriptor.
  add_executable(test_descriptor_trim tests/test_descriptor_trim.cpp)
  target_link_libraries(test_descriptor_trim PRIVATE sonora_control sonora_api_fake)
  add_test(NAME descriptor_trim COMMAND test_descriptor_trim)
  add_executable(test_plugin_catalog tests/test_plugin_catalog.cpp)
  target_link_libraries(test_plugin_catalog PRIVATE sonora_control sonora_backend_fake Threads::Threads)
  add_dependencies(test_plugin_catalog fake_plugin_host)
  add_test(NAME plugin_catalog COMMAND test_plugin_catalog --host $<TARGET_FILE:fake_plugin_host>)
  # --read-preset from the engine's side (ADR-0029 §5): the probe's timeout
  # and crash rule, and a crashing preset never read again until a rescan.
  add_executable(test_factory_preset_reader tests/test_factory_preset_reader.cpp)
  target_link_libraries(test_factory_preset_reader PRIVATE sonora_control)
  add_dependencies(test_factory_preset_reader fake_plugin_host)
  add_test(NAME factory_preset_reader COMMAND test_factory_preset_reader --host $<TARGET_FILE:fake_plugin_host>)
  # plugin.rescan forgets the reader's Blocked presets (ADR-0144 amendment).
  add_executable(test_plugin_rescan_presets tests/test_plugin_rescan_presets.cpp)
  target_link_libraries(test_plugin_rescan_presets PRIVATE sonora_control sonora_backend_fake Threads::Threads)
  add_dependencies(test_plugin_rescan_presets fake_plugin_host)
  add_test(NAME plugin_rescan_presets COMMAND test_plugin_rescan_presets --host $<TARGET_FILE:fake_plugin_host>)
  # Wall-clock deadline (a poll with a timeout): alone under `ctest -j`, and
  # one at a time under the sanitizers (tools/local-ci.sh, label timing),
  # where it flaked beside the other tests (2026-11-07).
  set_tests_properties(factory_preset_reader PROPERTIES RUN_SERIAL TRUE)
  set_property(TEST factory_preset_reader APPEND PROPERTY LABELS timing)
  # A real cold and warm scan, timed by hand against the real host (never
  # run by ctest: minutes, and the machine's figure).
  add_executable(measure_plugin_scan tests/measure_plugin_scan.cpp)
  target_link_libraries(measure_plugin_scan PRIVATE sonora_control)
endif()

# ADR-0296: mix-only revisions build no plan; what is heard equals a full
# build; a rider that leaves is put back; one notice per unplayable fault.
add_executable(test_missing_source_plan tests/test_missing_source_plan.cpp)
target_link_libraries(test_missing_source_plan PRIVATE sonora_control)
add_test(NAME missing_source_plan COMMAND test_missing_source_plan)

# Hard clip edges are smoothed in the plan, splits stay exact (ADR-0386).
add_executable(test_edge_declick tests/test_edge_declick.cpp)
target_link_libraries(test_edge_declick PRIVATE sonora_control)
add_test(NAME edge_declick COMMAND test_edge_declick)
add_executable(test_missing_media_server tests/test_missing_media_server.cpp)
target_link_libraries(test_missing_media_server PRIVATE sonora_control sonora_backend_fake)
add_test(NAME missing_media_server COMMAND test_missing_media_server)
add_executable(test_mix_only_revision tests/test_mix_only_revision.cpp)
target_link_libraries(test_mix_only_revision PRIVATE sonora_control sonora_backend_fake)
add_test(NAME mix_only_revision COMMAND test_mix_only_revision)
# The strip's trim, phase and filters move with their track (ADR-0387).
add_executable(test_strip_top_moves tests/test_strip_top_moves.cpp)
target_link_libraries(test_strip_top_moves PRIVATE sonora_control sonora_backend_fake)
add_test(NAME strip_top_moves COMMAND test_strip_top_moves)

# The bus fader and the bus meter, by send and by output routing (plan
# mixer.bus_fader_vu, slice A1).
add_executable(test_bus_fader_meter tests/test_bus_fader_meter.cpp)
target_link_libraries(test_bus_fader_meter PRIVATE sonora_control sonora_backend_fake Threads::Threads)
add_test(NAME bus_fader_meter COMMAND test_bus_fader_meter)
# Its bench at 100 x 200, gated on plan and allocation counts (it replaces
# operator new to count them); the drain time is printed only.
add_executable(measure_mix_move tests/measure_mix_move.cpp)
target_link_libraries(measure_mix_move PRIVATE sonora_control sonora_backend_fake)
add_test(NAME mix_move_bench COMMAND measure_mix_move)
set_tests_properties(mix_move_bench PROPERTIES RUN_SERIAL TRUE LABELS perf)
# An insert's bypass, parameters and state name build no plan either
# (keeps_plan(), revision_kind.h); with a real host further down.
add_executable(test_insert_value_revision tests/test_insert_value_revision.cpp)
target_link_libraries(test_insert_value_revision PRIVATE sonora_control sonora_backend_fake)
add_test(NAME insert_value_revision COMMAND test_insert_value_revision)
# The plan's peak chunk demand in one sweep, against its definition.
add_executable(test_offline_window_wait tests/test_offline_window_wait.cpp)
target_link_libraries(test_offline_window_wait PRIVATE sonora_control)
add_test(NAME offline_window_wait COMMAND test_offline_window_wait)

add_executable(test_plan_demand tests/test_plan_demand.cpp)
target_link_libraries(test_plan_demand PRIVATE sonora_control)
add_test(NAME plan_demand COMMAND test_plan_demand)
# From a control to the sound, in milliseconds and blocks: by hand (the
# times are the machine's), built with the tests so it cannot rot.
add_executable(measure_control_latency tests/measure_control_latency.cpp
  tests/measure_control_hosted.cpp)
target_link_libraries(measure_control_latency PRIVATE
  sonora_control sonora_backend_fake Threads::Threads)

add_executable(test_playback_control tests/test_playback_control.cpp)
target_link_libraries(test_playback_control PRIVATE sonora_control)
add_test(NAME playback_control COMMAND test_playback_control)

# Record-ready survives a locate; Play after the click records (ADR-0009,
# update of 2026-12-03).
add_executable(test_record_ready_locate tests/test_record_ready_locate.cpp)
target_link_libraries(test_record_ready_locate PRIVATE sonora_control)
add_test(NAME record_ready_locate COMMAND test_record_ready_locate)

# The phone's play and stop never touch a take (ADR-0361 section 3).
add_executable(test_playback_only_commands tests/test_playback_only_commands.cpp)
target_link_libraries(test_playback_only_commands PRIVATE sonora_control)
add_test(NAME playback_only_commands COMMAND test_playback_only_commands)

# Record Safe on the arm commands (ADR-0245).
add_executable(test_record_safe_arm tests/test_record_safe_arm.cpp)
target_link_libraries(test_record_safe_arm PRIVATE sonora_control)
add_test(NAME record_safe_arm COMMAND test_record_safe_arm)

# Track structure while rolling (ADR-0023 §4): heard exactly through each
# swap, nothing allocated in process(); the arm and input follow the track.
add_executable(test_track_structure tests/test_track_structure.cpp)
target_link_libraries(test_track_structure PRIVATE sonora_control)
target_include_directories(test_track_structure PRIVATE ${CMAKE_SOURCE_DIR}/engine/core/tests)
add_test(NAME track_structure COMMAND test_track_structure)

# Choosing another playlist while rolling (ADR-0026 §3): heard exactly at
# the swap whatever the block sizes, nothing allocated in process().
add_executable(test_playlist_switch tests/test_playlist_switch.cpp)
target_link_libraries(test_playlist_switch PRIVATE sonora_control)
target_include_directories(test_playlist_switch PRIVATE ${CMAKE_SOURCE_DIR}/engine/core/tests)
add_test(NAME playlist_switch COMMAND test_playlist_switch)

# The click against model::MusicalMap through the plan builder and the
# controller (ADR-0020 §1), the document's count-off bars, the toggles.
add_executable(test_click_control tests/test_click.cpp)
target_link_libraries(test_click_control PRIVATE sonora_control)
add_test(NAME click_control COMMAND test_click_control)
# The click strip from the document: fader, mute, route (ADR-0355).
add_executable(test_click_strip_plan tests/test_click_strip_plan.cpp)
target_link_libraries(test_click_strip_plan PRIVATE sonora_control)
add_test(NAME click_strip_plan COMMAND test_click_strip_plan)

# State block layout 5 from a playing session (ADR-0009 update of
# 2026-11-01): bus peaks per side, the miss count, "Locating…".
add_executable(test_publisher_playback tests/test_publisher_playback.cpp)
target_link_libraries(test_publisher_playback PRIVATE sonora_control)
add_test(NAME publisher_playback COMMAND test_publisher_playback)

# PluginHosting against real hosts (ADR-0012 checklist 5): built where the
# host is (tools/build-plugins.sh, CI's plugins job).
if(TARGET sonora-plugin-host)
  add_executable(test_plugin_hosting tests/test_plugin_hosting.cpp)
  target_link_libraries(test_plugin_hosting PRIVATE sonora_control sonora_backend_fake)
  add_dependencies(test_plugin_hosting sonora-plugin-host sonora_test_lv2)
  set(_ph $<TARGET_FILE:test_plugin_hosting> --host $<TARGET_FILE:sonora-plugin-host>
          --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2)
  set(_ph_tests)
  foreach(scenario open_starts_silent new_insert_dry edit_keeps_old undo_abandons missing refused params lanes lanes_second_insert
                   down_keeps_latency gestures server values_while_starting reload_starts_afresh
                   repost_bypass_off render_solo render_unsolo_document render_solo_refused gesture_left_open failed_edit state_not_restored work_refused touch_faults work_refused_new_session server_work_refused server_touch_counts play_waits play_wait_bounded move_off_missing
                   play_no_hosting play_wait_cancel rescan_drops_stale rescan_loses_running
                   rescan_blocks_running state_flush server_state_flush flush_active_folder
                   flush_read_across_load state_read_timeout state_reads_in_turn plugin_files_restore
                   server_held_path_notice)
    add_test(NAME plugin_hosting_${scenario} COMMAND ${_ph} --scenario ${scenario})
    list(APPEND _ph_tests plugin_hosting_${scenario})
  endforeach()
  # What a client is told about a host, through the server (checklist 5).
  add_executable(test_plugin_hosting_server tests/test_plugin_hosting_server.cpp)
  target_link_libraries(test_plugin_hosting_server PRIVATE sonora_control sonora_backend_fake)
  add_dependencies(test_plugin_hosting_server sonora-plugin-host sonora_test_lv2)
  add_test(NAME plugin_hosting_server_crash_restart
           COMMAND $<TARGET_FILE:test_plugin_hosting_server> --host $<TARGET_FILE:sonora-plugin-host>
                   --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2 --scenario server_crash_restart)
  list(APPEND _ph_tests plugin_hosting_server_crash_restart)
  # ADR-0345: plugin.file.set/get through the server and the real host.
  add_executable(test_plugin_files_server tests/test_plugin_files_server.cpp)
  target_link_libraries(test_plugin_files_server PRIVATE sonora_control sonora_backend_fake)
  add_dependencies(test_plugin_files_server sonora-plugin-host sonora_test_lv2)
  add_test(NAME plugin_files_server
           COMMAND $<TARGET_FILE:test_plugin_files_server> --host $<TARGET_FILE:sonora-plugin-host>
                   --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2)
  list(APPEND _ph_tests plugin_files_server)
  add_dependencies(measure_control_latency sonora-plugin-host sonora_test_lv2)
  # A bypass and a value heard through the running chain, no plan built.
  add_dependencies(test_insert_value_revision sonora-plugin-host sonora_test_lv2)
  add_test(NAME insert_value_revision_hosted
           COMMAND $<TARGET_FILE:test_insert_value_revision> --host $<TARGET_FILE:sonora-plugin-host>
                   --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2)
  list(APPEND _ph_tests insert_value_revision_hosted)
  # The same with the plug-in that reports a latency: the host's read of
  # that port raced its run() (plugins/host lv2_host.cpp), and under TSan
  # each report cost the host its blocks until it stayed down.
  add_test(NAME insert_value_revision_hosted_latency
           COMMAND $<TARGET_FILE:test_insert_value_revision> --host $<TARGET_FILE:sonora-plugin-host>
                   --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2 --plugin latency)
  list(APPEND _ph_tests insert_value_revision_hosted_latency)
  # A chain edit is bridged from the old host to the new one (ADR-0012,
  # amendment of 2026-11-29): nothing silent, and edits against running
  # blocks.
  add_executable(test_chain_edit_bridge tests/test_chain_edit_bridge.cpp)
  target_link_libraries(test_chain_edit_bridge PRIVATE
    sonora_control sonora_backend_fake Threads::Threads)
  add_dependencies(test_chain_edit_bridge sonora-plugin-host sonora_test_lv2)
  foreach(scenario bridge stress)
    add_test(NAME chain_edit_${scenario}
             COMMAND $<TARGET_FILE:test_chain_edit_bridge> --host $<TARGET_FILE:sonora-plugin-host>
                     --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2 --scenario ${scenario})
    list(APPEND _ph_tests chain_edit_${scenario})
  endforeach()
  # A setting a plug-in reads only when activated, changed while it plays
  # (ADR-0237, amendment of 2026-12-27): heard, bridged, state kept.
  add_executable(test_plugin_reconfigure_heard tests/test_plugin_reconfigure_heard.cpp)
  target_link_libraries(test_plugin_reconfigure_heard PRIVATE
    sonora_control sonora_backend_fake Threads::Threads)
  add_dependencies(test_plugin_reconfigure_heard sonora-plugin-host sonora_test_lv2)
  add_test(NAME plugin_reconfigure_heard
           COMMAND $<TARGET_FILE:test_plugin_reconfigure_heard> --host $<TARGET_FILE:sonora-plugin-host>
                   --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2)
  list(APPEND _ph_tests plugin_reconfigure_heard)
  add_executable(test_plugin_reconfigure_hosting tests/test_plugin_reconfigure_hosting.cpp)
  target_link_libraries(test_plugin_reconfigure_hosting PRIVATE sonora_control sonora_backend_fake)
  add_dependencies(test_plugin_reconfigure_hosting sonora-plugin-host sonora_test_lv2)
  add_test(NAME plugin_reconfigure_hosting
           COMMAND $<TARGET_FILE:test_plugin_reconfigure_hosting> --host $<TARGET_FILE:sonora-plugin-host>
                   --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2)
  list(APPEND _ph_tests plugin_reconfigure_hosting)
  # The same with a host process killed inside the bridge: the replaced one,
  # the one played out after the last insert left, and the new one.
  add_executable(test_chain_edit_crash tests/test_chain_edit_crash.cpp)
  target_link_libraries(test_chain_edit_crash PRIVATE
    sonora_control sonora_backend_fake Threads::Threads)
  add_dependencies(test_chain_edit_crash sonora-plugin-host sonora_test_lv2)
  foreach(scenario old tail new)
    add_test(NAME chain_edit_crash_${scenario}
             COMMAND $<TARGET_FILE:test_chain_edit_crash> --host $<TARGET_FILE:sonora-plugin-host>
                     --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2 --scenario ${scenario})
    list(APPEND _ph_tests chain_edit_crash_${scenario})
  endforeach()
  add_dependencies(test_control_process_with sonora-plugin-host)
  add_test(NAME control_process_with_host
           COMMAND $<TARGET_FILE:test_control_process_with> --host $<TARGET_FILE:sonora-plugin-host>
                   --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2)
  list(APPEND _ph_tests control_process_with_host)
  # PluginEditors over PluginHosting (ADR-0088 follow-ups): LV2 and a deaf
  # host need no display; the VST3 editor class runs on a private Xvfb.
  add_executable(test_plugin_editors_hosting tests/test_plugin_editors_hosting.cpp)
  target_link_libraries(test_plugin_editors_hosting PRIVATE sonora_control sonora_backend_fake)
  add_dependencies(test_plugin_editors_hosting sonora-plugin-host sonora_test_lv2)
  set(_pe $<TARGET_FILE:test_plugin_editors_hosting> --host $<TARGET_FILE:sonora-plugin-host>
          --bundle ${CMAKE_BINARY_DIR}/lv2/sonora-test.lv2)
  foreach(scenario lv2_failed deaf_host)
    add_test(NAME plugin_editors_hosting_${scenario} COMMAND ${_pe} --scenario ${scenario})
    list(APPEND _ph_tests plugin_editors_hosting_${scenario})
  endforeach()
  if(TARGET sonora_test_vst3 AND SONORA_XVFB_RUN)
    add_dependencies(test_plugin_editors_hosting sonora_test_vst3)
    foreach(scenario open_raise_close swap_closes host_crash)
      add_test(NAME plugin_editors_hosting_${scenario}
               COMMAND ${SONORA_XVFB_RUN} -a -s "-screen 0 1280x800x24 -nolisten tcp"
                       ${_pe} --bundle ${CMAKE_BINARY_DIR}/vst3/sonora-test.vst3 --scenario ${scenario})
      list(APPEND _ph_tests plugin_editors_hosting_${scenario})
    endforeach()
  endif()
  # native.editors (ADR-0057): the real host, a AS EQ and its descriptor.
  get_property(_eq_mono_uri GLOBAL PROPERTY SONORA_NATIVE_eq-mono_LV2_URI)
  if(_eq_mono_uri)
    add_dependencies(test_plugin_hosting sonora_native_bundles)
    add_test(NAME plugin_hosting_telemetry
             COMMAND ${_ph} --bundle ${SONORA_NATIVE_LV2_DIR}/sonora-eq-mono.lv2
                     --eq-uri ${_eq_mono_uri}
                     --eq-descriptor ${SONORA_NATIVE_LV2_DIR}/sonora-eq-mono.lv2/descriptor.json
                     --scenario telemetry)
    list(APPEND _ph_tests plugin_hosting_telemetry)
  endif()
  set_tests_properties(${_ph_tests} PROPERTIES LABELS "plugins;timing" RUN_SERIAL TRUE)
  if(SONORA_PLUGIN_TESTS_ALLOW_SKIP)
    set_tests_properties(${_ph_tests} PROPERTIES SKIP_RETURN_CODE 77)
  endif()
endif()

# Record then play back against drivers/fake (ADR-0007 §7): a test-only
# edge, as in engine/core; sonora_control links no driver.
add_executable(test_playback_fake tests/test_playback_fake.cpp)
target_link_libraries(test_playback_fake PRIVATE sonora_control sonora_backend_fake)
add_test(NAME playback_fake COMMAND test_playback_fake)

# The docker PLAYBACK check's loopback in process, under jittered periods
# and the reader and control threads running free.
add_executable(test_playback_loopback tests/test_playback_loopback.cpp)
target_link_libraries(test_playback_loopback PRIVATE
  sonora_control sonora_backend_fake Threads::Threads)
add_test(NAME playback_loopback COMMAND test_playback_loopback)

# ADR-0009's request-to-start latency and plan build time, measured by hand
# (the figures depend on the machine, and a run takes a minute): built with
# the tests so it cannot rot, never run by ctest.
add_executable(measure_playback tests/measure_playback.cpp)
target_link_libraries(measure_playback PRIVATE sonora_control sonora_backend_fake)

# Takes on disk the open session does not name: what is offered, and how
# placing it goes in (session-format.md, "Crash recovery").
add_executable(test_orphan_offer tests/test_orphan_offer.cpp)
target_link_libraries(test_orphan_offer PRIVATE sonora_control)
add_test(NAME orphan_offer COMMAND test_orphan_offer)

# A pass of live automation into the document (ADR-0027 §3): thinned, the
# lane kept outside what was written, one "Automation Write" step.
add_executable(test_automation_writer tests/test_automation_writer.cpp)
target_include_directories(test_automation_writer PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_automation_writer PRIVATE sonora_control)
add_test(NAME automation_writer COMMAND test_automation_writer)

# The mix assistant's rule-based planners (ADR-0045): analysis, gain staging,
# bus structure, parallel sends; and the command line that prints a plan.
add_executable(sonora-mixplan src/mixplan_main.cpp)
target_link_libraries(sonora-mixplan PRIVATE sonora_control)
add_executable(test_mix_planner tests/test_mix_planner.cpp)
target_include_directories(test_mix_planner PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_mix_planner PRIVATE sonora_control)
add_test(NAME mix_planner COMMAND test_mix_planner)
add_executable(test_mix_planner_inserts tests/test_mix_planner_inserts.cpp)
target_include_directories(test_mix_planner_inserts PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_mix_planner_inserts PRIVATE sonora_control)
add_test(NAME mix_planner_inserts COMMAND test_mix_planner_inserts)
add_executable(test_mix_planner_automated tests/test_mix_planner_automated.cpp)
target_include_directories(test_mix_planner_automated PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_mix_planner_automated PRIVATE sonora_control)
add_test(NAME mix_planner_automated COMMAND test_mix_planner_automated)
# The ambience contract (ADR-0335): sub-roles, fake style table, hard limits.
add_executable(test_mix_space_contract tests/test_mix_space_contract.cpp)
target_include_directories(test_mix_space_contract PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_mix_space_contract PRIVATE sonora_control)
add_test(NAME mix_space_contract COMMAND test_mix_space_contract)
# The ambience planner (plan ai.mix_space PR C): returns by sub-role, styles, limits.
add_executable(test_mix_space_plan tests/test_mix_space_plan.cpp)
target_include_directories(test_mix_space_plan PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_mix_space_plan PRIVATE sonora_control)
add_test(NAME mix_space_plan COMMAND test_mix_space_plan)
# The Mix Assistant's engine half (ADR-0307): the service on a History, the
# bundle against the assistant's golden file, the commands through the server.
add_executable(test_mix_assist_service tests/test_mix_assist_service.cpp)
target_include_directories(test_mix_assist_service PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_mix_assist_service PRIVATE sonora_control)
add_test(NAME mix_assist_service COMMAND test_mix_assist_service)
add_executable(test_feature_extract tests/test_feature_extract.cpp)
target_link_libraries(test_feature_extract PRIVATE sonora_control sonora_json)
target_compile_definitions(test_feature_extract PRIVATE
                           BUNDLE_GOLDEN="${CMAKE_SOURCE_DIR}/assistant/tests/data/bundle.json")
add_test(NAME feature_extract COMMAND test_feature_extract)
add_executable(test_mix_assist_commands tests/test_mix_assist_commands.cpp)
target_link_libraries(test_mix_assist_commands PRIVATE sonora_control Threads::Threads)
add_test(NAME mix_assist_commands COMMAND test_mix_assist_commands)
add_executable(test_mix_assist_recording tests/test_mix_assist_recording.cpp)
target_link_libraries(test_mix_assist_recording PRIVATE sonora_control sonora_backend_fake)
add_test(NAME mix_assist_recording COMMAND test_mix_assist_recording)
add_executable(test_guitar_rebuild_apply tests/test_guitar_rebuild_apply.cpp)
target_include_directories(test_guitar_rebuild_apply PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_guitar_rebuild_apply PRIVATE sonora_control)
add_test(NAME guitar_rebuild_apply COMMAND test_guitar_rebuild_apply)
add_executable(test_guitar_rebuild_render_apply tests/test_guitar_rebuild_render_apply.cpp)
target_include_directories(test_guitar_rebuild_render_apply PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_guitar_rebuild_render_apply PRIVATE sonora_control)
add_test(NAME guitar_rebuild_render_apply COMMAND test_guitar_rebuild_render_apply)
# AS Guitar Layer's render placed as one mix.plan.apply (ADR-0381 §4).
add_executable(test_guitar_layer_apply tests/test_guitar_layer_apply.cpp)
target_include_directories(test_guitar_layer_apply PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
target_link_libraries(test_guitar_layer_apply PRIVATE sonora_control)
add_test(NAME guitar_layer_apply COMMAND test_guitar_layer_apply)

# GetState deadlines and the one-copying-save-at-a-time queue (ADR-0151
# sections 1 and 4) on a fake clock: no host, no sleep.
add_executable(test_plugin_hosting_state_wait tests/test_plugin_hosting_state_wait.cpp)
target_link_libraries(test_plugin_hosting_state_wait PRIVATE sonora_control)
add_test(NAME plugin_hosting_state_wait COMMAND test_plugin_hosting_state_wait)

# When a reconfiguring value is applied, and which parameters are ones: a
# fake clock and descriptor text, no host.
add_executable(test_plugin_reconfigure tests/test_plugin_reconfigure.cpp)
target_link_libraries(test_plugin_reconfigure PRIVATE sonora_control)
add_test(NAME plugin_reconfigure COMMAND test_plugin_reconfigure)

# The hosts' touch counters into the state block (ADR-0012 checklist 5,
# state layout 9): a fake count source, the real publisher, no host.
add_executable(test_plugin_insert_counts tests/test_plugin_insert_counts.cpp)
target_link_libraries(test_plugin_insert_counts PRIVATE sonora_control)
add_test(NAME plugin_insert_counts COMMAND test_plugin_insert_counts)

# ADR-0391: plug-in blocks that came back late while rolling, added up over
# host restarts and said once per roll.
add_executable(test_late_plugins tests/test_late_plugins.cpp)
target_link_libraries(test_late_plugins PRIVATE sonora_control)
add_test(NAME late_plugins COMMAND test_late_plugins)

# Reverb and delay space of a reference recording (ADR-0045 8).
add_executable(test_space_measure tests/test_space_measure.cpp)
target_link_libraries(test_space_measure PRIVATE sonora_control)
add_test(NAME space_measure COMMAND test_space_measure)

# ADR-0273's mono, odd and shared output paths taken through the server.
add_executable(test_direct_hw_server tests/test_direct_hw_server.cpp)
target_link_libraries(test_direct_hw_server PRIVATE sonora_control sonora_backend_fake)
add_test(NAME direct_hw_server COMMAND test_direct_hw_server)

# Combine to Stereo / Split to Mono through the server (ADR-0279, protocol
# 98): one id and two ids, the undo step, the held notices.
add_executable(test_stereo_commands tests/test_stereo_commands.cpp)
target_link_libraries(test_stereo_commands PRIVATE sonora_control Threads::Threads)
add_test(NAME stereo_commands COMMAND test_stereo_commands)

# drivers.multi_interface S4 (ADR-0289): tracks bound to interfaces by unit
# key, and the session run over a FakeDeviceSet stepped by the test.
add_executable(test_device_binding tests/test_device_binding.cpp)
target_link_libraries(test_device_binding PRIVATE sonora_control)
add_test(NAME device_binding COMMAND test_device_binding)
add_executable(test_device_set_host tests/test_device_set_host.cpp)
target_link_libraries(test_device_set_host PRIVATE sonora_control sonora_backend_fake_devices)
add_test(NAME device_set_host COMMAND test_device_set_host)
# S5: the set behind the engine's one AudioBackend, the devices.* commands,
# the clock pin and the followers' outputs, on the stepped FakeDeviceSet.
add_executable(test_device_set_runtime tests/test_device_set_runtime.cpp)
target_link_libraries(test_device_set_runtime PRIVATE sonora_control sonora_backend_fake_devices)
add_test(NAME device_set_runtime COMMAND test_device_set_runtime)

# The mix agent's engine session (ADR-0337, ADR-0338, ADR-0341): the
# operator-only gate, the profile grant, one undo per job, the recording
# hold; the agent's trash and take-source guard.
add_executable(test_agent_session tests/test_agent_session.cpp)
target_link_libraries(test_agent_session PRIVATE sonora_control)
add_test(NAME agent_session COMMAND test_agent_session)
add_executable(test_agent_session_state tests/test_agent_session_state.cpp)
target_link_libraries(test_agent_session_state PRIVATE sonora_control)
target_include_directories(test_agent_session_state PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
add_test(NAME agent_session_state COMMAND test_agent_session_state)
add_executable(test_agent_files tests/test_agent_files.cpp)
target_link_libraries(test_agent_files PRIVATE sonora_control)
add_test(NAME agent_files COMMAND test_agent_files)
# Remove Unused Audio (ADR-0358): the reference set over fakes, the session
# trash on disk, and the six commands over a session folder.
add_executable(test_media_references tests/test_media_references.cpp)
target_link_libraries(test_media_references PRIVATE sonora_control)
add_test(NAME media_references COMMAND test_media_references)
add_executable(test_session_trash tests/test_session_trash.cpp)
target_link_libraries(test_session_trash PRIVATE sonora_control)
add_test(NAME session_trash COMMAND test_session_trash)
add_executable(test_unused_media_service tests/test_unused_media_service.cpp)
target_link_libraries(test_unused_media_service PRIVATE sonora_control sonora_model)
add_test(NAME unused_media_service COMMAND test_unused_media_service)
add_executable(test_unused_media_server tests/test_unused_media_server.cpp)
target_link_libraries(test_unused_media_server PRIVATE sonora_control Threads::Threads)
add_test(NAME unused_media_server COMMAND test_unused_media_server)
# The held destructive command and the measure render on the session
# (ADR-0341 amended, E2), the measure render itself, and the held command
# through the whole server.
add_executable(test_agent_hold tests/test_agent_hold.cpp)
target_link_libraries(test_agent_hold PRIVATE sonora_control)
add_test(NAME agent_hold COMMAND test_agent_hold)
# ADR-0380 item 9: the operator's choice, orphaned holds, saves over staged
# work; the agent's undo over its own commit.
foreach(_t agent_operator agent_undo)
  add_executable(test_${_t} tests/test_${_t}.cpp)
  target_link_libraries(test_${_t} PRIVATE sonora_control)
  add_test(NAME ${_t} COMMAND test_${_t})
endforeach()
# ADR-0348 on the engine: a region edit holds the commit in every mode;
# agent.command's track target; the interface's per-track mix toggles.
add_executable(test_agent_region_hold tests/test_agent_region_hold.cpp)
target_link_libraries(test_agent_region_hold PRIVATE sonora_control)
add_test(NAME agent_region_hold COMMAND test_agent_region_hold)
add_executable(test_agent_track_commands tests/test_agent_track_commands.cpp)
target_link_libraries(test_agent_track_commands PRIVATE sonora_control)
target_include_directories(test_agent_track_commands PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
add_test(NAME agent_track_commands COMMAND test_agent_track_commands)
# ADR-0380 E2: the document commands the engine stages for the agent, one
# test per domain file, and on the agent session (staged, one undo, Removed).
foreach(_t agent_cmd_tracks agent_cmd_regions agent_cmd_edit agent_cmd_session)
  add_executable(test_${_t} tests/test_${_t}.cpp)
  target_link_libraries(test_${_t} PRIVATE sonora_control)
  target_include_directories(test_${_t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  add_test(NAME ${_t} COMMAND test_${_t})
endforeach()
add_executable(test_agent_params tests/test_agent_params.cpp)
target_link_libraries(test_agent_params PRIVATE sonora_control)
add_test(NAME agent_params COMMAND test_agent_params)
# Renders offline on a worker as an offline bounce does: serial, as bounce.
add_executable(test_agent_measure tests/test_agent_measure.cpp)
target_link_libraries(test_agent_measure PRIVATE sonora_control Threads::Threads)
add_test(NAME agent_measure COMMAND test_agent_measure)
set_tests_properties(agent_measure PROPERTIES RUN_SERIAL TRUE LABELS timing)
add_executable(test_agent_server tests/test_agent_server.cpp)
target_link_libraries(test_agent_server PRIVATE sonora_control Threads::Threads)
add_test(NAME agent_server COMMAND test_agent_server)
# T3f: the agent's import converts into a free name and applies one edit.
add_executable(test_agent_import tests/test_agent_import.cpp)
target_link_libraries(test_agent_import PRIVATE sonora_control)
add_test(NAME agent_import COMMAND test_agent_import)
# ADR-0380: Full from the launch token, the held file acts, the commit's
# removed list; source.import_file staged in the job; both through the
# whole server.
add_executable(test_agent_held_file_acts tests/test_agent_held_file_acts.cpp)
target_link_libraries(test_agent_held_file_acts PRIVATE sonora_control)
add_test(NAME agent_held_file_acts COMMAND test_agent_held_file_acts)
add_executable(test_agent_import_file tests/test_agent_import_file.cpp)
target_link_libraries(test_agent_import_file PRIVATE sonora_control)
add_test(NAME agent_import_file COMMAND test_agent_import_file)
add_executable(test_agent_full_server tests/test_agent_full_server.cpp)
target_link_libraries(test_agent_full_server PRIVATE sonora_control Threads::Threads)
add_test(NAME agent_full_server COMMAND test_agent_full_server)
# The agent's save outranks every autosave made before it.
add_executable(test_agent_save_generation tests/test_agent_save_generation.cpp)
target_link_libraries(test_agent_save_generation PRIVATE sonora_control Threads::Threads)
add_test(NAME agent_save_generation COMMAND test_agent_save_generation)

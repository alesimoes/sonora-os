# The control API (ADR-0007 §4.1): the command vocabulary, the messages and
# their wire codec, the shared state block, StateView and EngineControl.
# Depends on common/base only (ADR-0007 §1).
add_library(sonora_api STATIC
  src/wire.cpp
  src/engine_settings_wire.cpp
  src/plugin_telemetry_wire.cpp
  src/plugin_band_layout.cpp
  src/plugin_trim_layout.cpp
  src/plugin_files_wire.cpp
  src/unused_media_wire.cpp
  src/unused_media_trash_wire.cpp
  src/unused_media_text.cpp
  src/meter_channel.cpp
  src/state_block.cpp
  src/state_view.cpp
  src/automatch_wire.cpp
  src/audio_device.cpp
  src/audio_output.cpp
  src/device_set_wire.cpp
  src/loop_preview.cpp
  src/missing_media_wire.cpp
  src/autosave_restore_wire.cpp
  src/mix_assist_wire.cpp
  src/mix_plan_ab_wire.cpp
  src/refx_style_wire.cpp
  src/guitar_rebuild_wire.cpp
  src/guitar_rebuild_curve.cpp
  src/guitar_rebuild_tolerance.cpp
  src/guitar_rebuild_render.cpp
  src/guitar_layer.cpp
  src/guitar_layer_wire.cpp
  src/json_lite.cpp
  src/agent_control_wire.cpp
  src/agent_policy.cpp
  src/agent_command_wire.cpp
  src/agent_operator_wire.cpp
  src/agent_import_file_wire.cpp
  src/agent_ui_relay.cpp
  src/about_wire.cpp
  src/loudness_monitor_wire.cpp
  src/balance_analysis_wire.cpp
)
target_include_directories(sonora_api PUBLIC include)
target_link_libraries(sonora_api PUBLIC sonora_base Threads::Threads)

# FakeEngine, the provider's fake (ADR-0007 §7), and the conformance suite it
# shares with InProcessEngine. Test support, not the contract: the fake links
# common/model so that its model path is the real apply(), not a second one.
add_subdirectory(testing)
add_subdirectory(conformance)

add_executable(test_api_wire tests/test_wire.cpp)
target_link_libraries(test_api_wire PRIVATE sonora_api)
add_test(NAME api_wire COMMAND test_api_wire)

# Bounce Mix's wire argument (contract only, protocol version pending).
add_executable(test_bounce_wire tests/test_bounce_wire.cpp)
target_link_libraries(test_bounce_wire PRIVATE sonora_api)
add_test(NAME bounce_wire COMMAND test_bounce_wire)

# Offline bounce with inserts (ADR-0305): capability and which inserts can.
add_executable(test_bounce_offline_wire tests/test_bounce_offline_wire.cpp)
target_link_libraries(test_bounce_offline_wire PRIVATE sonora_api)
add_test(NAME bounce_offline_wire COMMAND test_bounce_offline_wire)

# The bounce result and its dropouts (ADR-0306, protocol 109), with the fake.
add_executable(test_bounce_report_wire tests/test_bounce_report_wire.cpp)
target_link_libraries(test_bounce_report_wire PRIVATE sonora_api_fake sonora_model)
add_test(NAME bounce_report_wire COMMAND test_bounce_report_wire)

# The bounce source and MP3 words, and the fake's gate on them (ADR-0263).
add_executable(test_bounce_source_wire tests/test_bounce_source_wire.cpp)
target_link_libraries(test_bounce_source_wire PRIVATE sonora_api_fake sonora_model)
add_test(NAME bounce_source_wire COMMAND test_bounce_source_wire)

# Export Stems' wire argument over the bounce one (ADR-0085, no protocol bump).
add_executable(test_stems_wire tests/test_stems_wire.cpp)
target_link_libraries(test_stems_wire PRIVATE sonora_api)
add_test(NAME stems_wire COMMAND test_stems_wire)

# Render in place's wire argument (ADR-0051, protocol 56).
add_executable(test_render_wire tests/test_render_wire.cpp)
target_link_libraries(test_render_wire PRIVATE sonora_api)
add_test(NAME render_wire COMMAND test_render_wire)

# SetAutomatchMs, the AutoMatch time preference (ADR-0233, protocol 72).
add_executable(test_api_wire_automatch tests/test_wire_automatch.cpp)
target_link_libraries(test_api_wire_automatch PRIVATE sonora_api)
add_test(NAME api_wire_automatch COMMAND test_api_wire_automatch)

# Plug-in editors on the wire (ADR-0088, protocol 73): the commands and the
# event round-trip, refusals, and the fake engine's editor rules.
add_executable(test_api_plugin_editor tests/test_plugin_editor_wire.cpp)
target_link_libraries(test_api_plugin_editor PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_plugin_editor COMMAND test_api_plugin_editor)

# The audio device list and select (ADR-0248, protocol 78): the event text
# round-trip, the wire's refusals, the commands.
add_executable(test_api_audio_device tests/test_audio_device_wire.cpp)
target_link_libraries(test_api_audio_device PRIVATE sonora_api)
add_test(NAME api_audio_device COMMAND test_api_audio_device)
# The output device apart from the input's (ADR-0248 amendment of 2026-12-27).
add_executable(test_api_audio_output tests/test_audio_output_wire.cpp)
target_link_libraries(test_api_audio_output PRIVATE sonora_api)
add_test(NAME api_audio_output COMMAND test_api_audio_output)
# LTC sync on the wire (ADR-0124 amendment of 2026-11-15, protocol 96): the
# argument, the shared checks, the event and the fake engine's rules.
add_executable(test_api_ltc_sync tests/test_ltc_sync_wire.cpp)
target_link_libraries(test_api_ltc_sync PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_ltc_sync COMMAND test_api_ltc_sync)

# The loop preview (ADR-0260, protocol 88): the argument and event
# round-trip, the wire's refusals, the fake engine's refusals while recording
# and of a file past the preallocated preview.
add_executable(test_api_loop_preview tests/test_loop_preview_wire.cpp)
target_link_libraries(test_api_loop_preview PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_loop_preview COMMAND test_api_loop_preview)

# The engine switched to a session's rate (ADR-0270, protocol 92): the
# argument's refusals, the fake engine's switch and its refusal over a take.
add_executable(test_api_engine_rate tests/test_engine_rate_wire.cpp)
target_link_libraries(test_api_engine_rate PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_engine_rate COMMAND test_api_engine_rate)

# The blocked-by-operator marker on PluginInfo::refusal (ADR-0065).
add_executable(test_plugin_refusal tests/test_plugin_refusal.cpp)
target_link_libraries(test_plugin_refusal PRIVATE sonora_api)
add_test(NAME api_plugin_refusal COMMAND test_plugin_refusal)

# Side-chain keys on the wire (ADR-0058): links the model, as the fake does,
# to encode the operation the request carries.
add_executable(test_api_wire_insert_key tests/test_wire_insert_key.cpp)
target_link_libraries(test_api_wire_insert_key PRIVATE sonora_api sonora_model)
add_test(NAME api_wire_insert_key COMMAND test_api_wire_insert_key)

# The engine settings pair (ADR-0204, protocol 71) and its header-only fake;
# the fake's include directory without sonora_api_fake, which needs the model.
add_executable(test_api_engine_settings_wire tests/test_engine_settings_wire.cpp)
target_include_directories(test_api_engine_settings_wire PRIVATE testing/include)
target_link_libraries(test_api_engine_settings_wire PRIVATE sonora_api)
add_test(NAME api_engine_settings_wire COMMAND test_api_engine_settings_wire)
# The default record folder (ADR-0204 amendment of 2026-11-15, protocol 76).
add_executable(test_api_record_folder_wire tests/test_record_folder_wire.cpp)
target_include_directories(test_api_record_folder_wire PRIVATE testing/include)
target_link_libraries(test_api_record_folder_wire PRIVATE sonora_api)
add_test(NAME api_record_folder_wire COMMAND test_api_record_folder_wire)

add_executable(test_api_state_view tests/test_state_view.cpp)
target_link_libraries(test_api_state_view PRIVATE sonora_api)
add_test(NAME api_state_view COMMAND test_api_state_view)
add_executable(test_api_state_touches tests/test_state_touches.cpp)
target_link_libraries(test_api_state_touches PRIVATE sonora_api)
add_test(NAME api_state_touches COMMAND test_api_state_touches)

# Layout 9 (ADR-0244): the aux returns and the Master's chain.
add_executable(test_api_state_view_buses tests/test_state_view_buses.cpp)
target_link_libraries(test_api_state_view_buses PRIVATE sonora_api)
add_test(NAME api_state_view_buses COMMAND test_api_state_view_buses)

# Layout 12: the meters' correlation and stereo balances.
add_executable(test_api_state_stereo_meter tests/test_state_stereo_meter.cpp)
target_link_libraries(test_api_state_stereo_meter PRIVATE sonora_api)
add_test(NAME api_state_stereo_meter COMMAND test_api_state_stereo_meter)

add_executable(test_api_fake_engine tests/test_fake_engine.cpp)
target_link_libraries(test_api_fake_engine PRIVATE sonora_api_fake sonora_api_conformance
                                                   sonora_model)
add_test(NAME api_conformance_fake COMMAND test_api_fake_engine)

# transport.varispeed (ADR-0190, no protocol bump): the shared argument
# parser, and the fake engine holding and refusing the ratio.
add_executable(test_varispeed_command tests/test_varispeed_command.cpp)
target_link_libraries(test_varispeed_command PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_varispeed_command COMMAND test_varispeed_command)

# Record Safe (ADR-0245): the fake engine refuses to arm a safe track as the
# engine does.
add_executable(test_api_fake_record_safe tests/test_fake_record_safe.cpp)
target_link_libraries(test_api_fake_record_safe PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_fake_record_safe COMMAND test_api_fake_record_safe)
# The strip filters (ADR-0371, protocol 123): defaults, clamping, the
# toggle commands and a SetMix with filters through the fake engine.
add_executable(test_api_track_filters_wire tests/test_track_filters_wire.cpp)
target_link_libraries(test_api_track_filters_wire PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_track_filters_wire COMMAND test_api_track_filters_wire)

# Aux return and Master automation modes (ADR-0027 §10, protocol 127).
add_executable(test_api_strip_automation_wire tests/test_strip_automation_wire.cpp)
target_link_libraries(test_api_strip_automation_wire PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_strip_automation_wire COMMAND test_api_strip_automation_wire)

# The AS Track Finisher's status and Learn (ADR-0356 section 15, protocol
# 128): the texts, the fake, the catalogue.
add_executable(test_api_finisher_control tests/test_finisher_control_wire.cpp)
target_link_libraries(test_api_finisher_control PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_finisher_control COMMAND test_api_finisher_control)

# latency.report (protocol 129, plan engine.bounce_realtime_lead B1): a fake
# state block's numbers in the report, its JSON against the schema in ssp/v1.
add_executable(test_api_latency_report tests/test_latency_report_wire.cpp)
target_link_libraries(test_api_latency_report PRIVATE sonora_api_fake sonora_json)
add_test(NAME api_latency_report
         COMMAND test_api_latency_report ${PROJECT_SOURCE_DIR}/docs/protocol/ssp/v1)

# A plugin editor's live graphs (ADR-0272, protocol 95): PluginTelemetry's
# spectrum and gain-reduction history, and the watch commands' argument.
add_executable(test_api_plugin_graphs tests/test_plugin_graphs_wire.cpp)
target_link_libraries(test_api_plugin_graphs PRIVATE sonora_api)
add_test(NAME api_plugin_graphs COMMAND test_api_plugin_graphs)

# Four published curves per plug-in (ADR-0352, protocol 117).
add_executable(test_api_plugin_curves tests/test_plugin_curves_wire.cpp)
target_link_libraries(test_api_plugin_curves PRIVATE sonora_api)
add_test(NAME api_plugin_curves COMMAND test_api_plugin_curves)

# Direct hardware outputs (ADR-0273, protocol 96): Hello's output names, the
# device report's, the fake's at 10, 12 and 20 outputs, RouteToHardware.
add_executable(test_api_direct_hw_wire tests/test_direct_hw_wire.cpp)
target_link_libraries(test_api_direct_hw_wire PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_direct_hw_wire COMMAND test_api_direct_hw_wire)

# Two or more audio interfaces (ADR-0289, protocol 101): the DeviceSet event
# round-trip and refusals, the commands, state layout 11's interfaces.
add_executable(test_api_device_set tests/test_device_set_wire.cpp)
target_link_libraries(test_api_device_set PRIVATE sonora_api)
add_test(NAME api_device_set COMMAND test_api_device_set)
add_executable(test_api_device_set_extras tests/test_device_set_extras.cpp)
target_link_libraries(test_api_device_set_extras PRIVATE sonora_api)
add_test(NAME api_device_set_extras COMMAND test_api_device_set_extras)

# Missing media (ADR-0301, protocol 104): the standing MissingMedia event's
# round trip and refusals, and the fake's set and its RelinkSource.
add_executable(test_api_missing_media tests/test_missing_media_wire.cpp)
target_link_libraries(test_api_missing_media PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_missing_media COMMAND test_api_missing_media)

# Restore from autosave (ADR-0303, protocol 105).
add_executable(test_api_autosave_restore tests/test_autosave_restore_wire.cpp)
target_link_libraries(test_api_autosave_restore PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_autosave_restore COMMAND test_api_autosave_restore)

# The Mix Assistant's wire (ADR-0307, protocol 106).
add_executable(test_api_mix_assist tests/test_mix_assist_wire.cpp)
target_link_libraries(test_api_mix_assist PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_mix_assist COMMAND test_api_mix_assist)

# Mix plan notes' sibling: A/B at matched loudness (ADR-0347, protocol 114).
add_executable(test_api_mix_plan_ab tests/test_mix_plan_ab_wire.cpp)
target_link_libraries(test_api_mix_plan_ab PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_mix_plan_ab COMMAND test_api_mix_plan_ab)
# mix.refx.register, a reference style's numbers (ADR-0349, protocol 116).
add_executable(test_api_refx_style tests/test_refx_style_wire.cpp)
target_link_libraries(test_api_refx_style PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_refx_style COMMAND test_api_refx_style)

# Guitar Rebuild's proposal (ADR-0379): JSON round-trip, refusals, and its
# apply through mix.plan.apply on the fake.
add_executable(test_api_guitar_rebuild tests/test_guitar_rebuild_wire.cpp)
target_link_libraries(test_api_guitar_rebuild PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_guitar_rebuild COMMAND test_api_guitar_rebuild)
add_executable(test_api_guitar_rebuild_fine tests/test_guitar_rebuild_fine.cpp)
target_link_libraries(test_api_guitar_rebuild_fine PRIVATE sonora_api_fake)
add_test(NAME api_guitar_rebuild_fine COMMAND test_api_guitar_rebuild_fine)
# AS Guitar Layer's document (ADR-0381): JSON round-trip of every field,
# refusals, the threshold and shift rules, and the fake's render as one
# mix.plan.apply on the fake engine.
add_executable(test_api_guitar_layer tests/test_guitar_layer_wire.cpp)
target_link_libraries(test_api_guitar_layer PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_guitar_layer COMMAND test_api_guitar_layer)

# The loudness monitor's scope ring and tap in the state block (ADR-0354,
# layout 14), and its two commands on the wire (protocol 120).
add_executable(test_contract_scope_ring tests/test_scope_ring.cpp)
target_link_libraries(test_contract_scope_ring PRIVATE sonora_api_fake Threads::Threads)
add_test(NAME contract_scope_ring COMMAND test_contract_scope_ring)
# ADR-0367: the insert width rule and the catalog's widen flag.
add_executable(test_api_chain_width tests/test_chain_width.cpp)
target_link_libraries(test_api_chain_width PRIVATE sonora_api)
add_test(NAME api_chain_width COMMAND test_api_chain_width)

add_executable(test_api_loudness_monitor tests/test_loudness_monitor_wire.cpp)
target_link_libraries(test_api_loudness_monitor PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_loudness_monitor COMMAND test_api_loudness_monitor)

# The Reference view's commands and BalanceSpectra (ADR-0419, protocol 135).
add_executable(test_api_balance_analysis tests/test_balance_analysis_wire.cpp)
target_link_libraries(test_api_balance_analysis PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_balance_analysis COMMAND test_api_balance_analysis)

# The banded panel layout hint on the wire, and the fake banded plug-in
# (ADR-0308, protocol 107).
add_executable(test_api_band_layout tests/test_band_layout_wire.cpp)
target_link_libraries(test_api_band_layout PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_band_layout COMMAND test_api_band_layout)

# Meter channel layout on the wire, and the fake stereo-meter plug-in
# (ADR-0298, protocol 108).
add_executable(test_api_meter_channel tests/test_meter_channel_wire.cpp)
target_link_libraries(test_api_meter_channel PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_meter_channel COMMAND test_api_meter_channel)

# The agent session's wire and ADR-0338's policy tables (ADR-0337, protocol 110).
add_executable(test_api_agent_control_wire tests/test_agent_control_wire.cpp)
target_link_libraries(test_api_agent_control_wire PRIVATE sonora_api)
add_test(NAME api_agent_control_wire COMMAND test_api_agent_control_wire)

# agent.choice and the held command's agent.diff line (ADR-0380 item 9): the
# texts, the fake that answers them, and its save refusal.
add_executable(test_api_agent_operator tests/test_agent_operator.cpp)
target_link_libraries(test_api_agent_operator PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_agent_operator COMMAND test_api_agent_operator)

# The agent session's fake: staging, refusals, one-undo commit, rebase or
# kAgentStale, recording hold (ADR-0337, ADR-0338).
add_executable(test_api_agent_fake_session tests/test_agent_fake_session.cpp)
target_link_libraries(test_api_agent_fake_session PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_agent_fake_session COMMAND test_api_agent_fake_session)

# ADR-0341's policy profiles (Careful, Full), agent.command's checks and
# the fake session under each profile (protocol 111).
add_executable(test_api_agent_policy_profile tests/test_agent_policy_profile.cpp)
target_link_libraries(test_api_agent_policy_profile PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_agent_policy_profile COMMAND test_api_agent_policy_profile)

# ADR-0348: agent.command's target, the held region edits and the held
# import (protocol 115).
add_executable(test_api_agent_destructive_edits tests/test_agent_destructive_edits.cpp)
target_link_libraries(test_api_agent_destructive_edits PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_agent_destructive_edits COMMAND test_api_agent_destructive_edits)

# ADR-0380: Full from the first call for the launch token, held file acts,
# the commit's removed list, MIDI never.
add_executable(test_api_agent_full_default tests/test_agent_full_default.cpp)
target_link_libraries(test_api_agent_full_default PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_agent_full_default COMMAND test_api_agent_full_default)

# ADR-0380 §4: source.import_file's argument; staged commands and the
# held-command rule the engine and the fake share.
add_executable(test_api_agent_import_file tests/test_agent_import_file.cpp)
target_link_libraries(test_api_agent_import_file PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_agent_import_file COMMAND test_api_agent_import_file)

# ADR-0380 E2/U2: the staged document commands, the relayed interface
# commands and their wire event.
add_executable(test_api_agent_parity tests/test_agent_parity.cpp)
target_link_libraries(test_api_agent_parity PRIVATE sonora_api)
add_test(NAME api_agent_parity COMMAND test_api_agent_parity)

# ssp/1's public schemas against their examples and the policy (ADR-0337).
# Test only: the schemas are JSON, read with common/json.
add_executable(test_api_ssp_schemas tests/test_ssp_schemas.cpp)
target_link_libraries(test_api_ssp_schemas PRIVATE sonora_api sonora_json)
add_test(NAME api_ssp_schemas
         COMMAND test_api_ssp_schemas ${PROJECT_SOURCE_DIR}/docs/protocol/ssp/v1)

# about.get and the about.info text (ADR-0343, protocol 112), and the fake
# under its conformance check, opted in and not.
add_executable(test_api_about tests/test_about_wire.cpp)
target_link_libraries(test_api_about PRIVATE sonora_api_fake sonora_api_conformance sonora_model)
add_test(NAME api_about COMMAND test_api_about)

# plugin.file.set/get and the insert.info text (ADR-0345, protocol 113), and
# the fake under its conformance check, opted in and not.
add_executable(test_api_plugin_files tests/test_plugin_files_wire.cpp)
target_link_libraries(test_api_plugin_files PRIVATE sonora_api_fake sonora_api_conformance sonora_model)
add_test(NAME api_plugin_files COMMAND test_api_plugin_files)

add_executable(test_api_unused_media tests/test_unused_media_wire.cpp)
target_link_libraries(test_api_unused_media PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_unused_media COMMAND test_api_unused_media)
add_executable(test_api_unused_media_fake tests/test_unused_media_fake.cpp)
target_link_libraries(test_api_unused_media_fake PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_unused_media_fake COMMAND test_api_unused_media_fake)

# The BandTrim layout kind on the wire (ADR-0345, protocol 113).
add_executable(test_api_trim_layout tests/test_trim_layout_wire.cpp)
target_link_libraries(test_api_trim_layout PRIVATE sonora_api_fake sonora_model)
add_test(NAME api_trim_layout COMMAND test_api_trim_layout)

# ADR-0341's coverage machinery: the schemas of the tools generated from the
# command catalogue (gen_ssp_command_tools writes them into docs/protocol/
# ssp/v1) and the test that fails when a catalogue command, a model operation
# or an engine request is neither a tool nor excluded with a reason.
add_library(sonora_ssp_command_tools STATIC tests/ssp_command_tools.cpp)
target_include_directories(sonora_ssp_command_tools PUBLIC tests)
target_link_libraries(sonora_ssp_command_tools PUBLIC sonora_api)
add_executable(gen_ssp_command_tools tests/gen_ssp_command_tools.cpp)
target_link_libraries(gen_ssp_command_tools PRIVATE sonora_ssp_command_tools)
add_executable(agent_tools_coverage_test tests/test_agent_tools_coverage.cpp)
target_link_libraries(agent_tools_coverage_test PRIVATE sonora_ssp_command_tools sonora_json
                                                        sonora_model)
add_test(NAME api_agent_tools_coverage
         COMMAND agent_tools_coverage_test ${PROJECT_SOURCE_DIR}/docs/protocol/ssp/v1)

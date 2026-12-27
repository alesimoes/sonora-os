# The session document (ADR-0007 §1, M8; ADR-0009). Layer 1. Standard C++17
# only (ADR-0008) and never on the audio thread (ADR-0007 §2): it allocates,
# shares ownership and holds strings. engine/control, ui/client and
# interchange link it; engine/core sees only the plan built from it. It links
# common/midi for notes (ADR-0014, the model-to-midi edge).
# apply.cpp and op_codec.cpp are split by family of operations (ADR-0059):
# each file visits one short variant, so no unit grows with all of them.
set(SONORA_MODEL_SOURCES
  src/apply.cpp
  src/stereo_pair.cpp
  src/stereo_combine_fake.cpp
  src/stereo_combine.cpp
  src/stereo_combine_clips.cpp
  src/stereo_combine_mix.cpp
  src/apply_applier.cpp
  src/apply_helpers.cpp
  src/apply_session.cpp
  src/apply_track.cpp
  src/apply_region.cpp
  src/apply_clip.cpp
  src/apply_playlist.cpp
  src/apply_playlist_regions.cpp
  src/apply_insert.cpp
  src/apply_mix.cpp
  src/apply_insert_key.cpp
  src/apply_routing.cpp
  src/apply_group.cpp
  src/apply_midi.cpp
  src/arrangement.cpp
  src/audition_params.cpp
  src/automation_dip.cpp
  src/automation_migrate_36.cpp
  src/range_shift.cpp
  src/range_clip_gain.cpp
  src/gain_line_level.cpp
  src/comping.cpp
  src/groups.cpp
  src/history.cpp
  src/insert_key.cpp
  src/insert_start.cpp
  src/key_follow.cpp
  src/insert_strips.cpp
  src/local_edit.cpp
  src/midi_json.cpp
  src/model.cpp
  src/musical_map.cpp
  src/op_codec.cpp
  src/op_codec_session.cpp
  src/op_codec_track.cpp
  src/op_codec_region.cpp
  src/op_codec_clip.cpp
  src/op_codec_playlist.cpp
  src/op_codec_insert.cpp
  src/op_codec_mix.cpp
  src/op_codec_group.cpp
  src/op_codec_midi.cpp
  src/op_codec_read.cpp
  src/op_codec_window_read.cpp
  src/op_codec_window_write.cpp
  src/op_codec_write.cpp
  src/plan.cpp
  src/preset_step.cpp
  src/match_track.cpp
  src/layer_track.cpp
  src/plan_sources.cpp
  src/record_arm.cpp
  src/sequence_file.cpp
  src/render_in_place.cpp
  src/replication.cpp
  src/session_file.cpp
  src/session_file_bundle.cpp
  src/session_file_migrate_early.cpp
  src/session_file_migrate.cpp
  src/session_file_write.cpp
  src/session_file_read_basics.cpp
  src/session_file_read_regions.cpp
  src/session_file_read_mix.cpp
  src/session_file_read_tracks.cpp
  src/session_file_key.cpp
  src/session_file_paths.cpp
  src/session_file_groups.cpp
  src/session_file_record_safe.cpp
  src/session_file_filters.cpp
  src/session_file_strip_modes.cpp
  src/apply_strip_automation.cpp
  src/track_filters.cpp
  src/track_filters_io.cpp
  src/input_stage.cpp
  src/input_stage_io.cpp
  src/session_file_input_unit.cpp
  src/session_file_click.cpp
  src/click_bus.cpp
  src/session_key.cpp
  src/session_template.cpp
  src/tempo_edit.cpp
)
add_library(sonora_model STATIC ${SONORA_MODEL_SOURCES})
target_include_directories(sonora_model PUBLIC include)
target_link_libraries(sonora_model PUBLIC sonora_midi PRIVATE sonora_json sonora_sha256)
# Debug builds audit every playlist edit (src/local_edit.h): the range-local
# operators and check against the whole-playlist ones, aborting on any
# difference.
target_compile_definitions(sonora_model PRIVATE $<$<CONFIG:Debug>:SONORA_MODEL_AUDIT=1>)

# The same library, audited in every configuration, for the model's own
# tests: the Release build CI runs still checks the local verdict against
# playlist_problem() after every member of every compound.
add_library(sonora_model_audited STATIC ${SONORA_MODEL_SOURCES})
target_include_directories(sonora_model_audited PUBLIC include)
target_link_libraries(sonora_model_audited PUBLIC sonora_midi PRIVATE sonora_json sonora_sha256)
target_compile_definitions(sonora_model_audited PRIVATE SONORA_MODEL_AUDIT=1)

add_executable(test_model_apply tests/test_apply.cpp)
target_link_libraries(test_model_apply PRIVATE sonora_model_audited)
add_test(NAME model_apply COMMAND test_model_apply)

# ADR-0016, section 3: a loop take's passes on playlists of their own,
# the chosen one on the active playlist, one undo step, and on the wire.
add_executable(test_model_record_loop_take tests/test_record_loop_take.cpp)
target_link_libraries(test_model_record_loop_take PRIVATE sonora_model_audited)
add_test(NAME model_record_loop_take COMMAND test_model_record_loop_take)

add_executable(test_model_history tests/test_history.cpp)
target_link_libraries(test_model_history PRIVATE sonora_model_audited)
add_test(NAME model_history COMMAND test_model_history)

# The frozen fixtures, one per format version, must load forever
# (session-format.md, "Versioning").
add_executable(test_model_session_file tests/test_session_file.cpp)
target_link_libraries(test_model_session_file PRIVATE sonora_model_audited)
target_compile_definitions(test_model_session_file PRIVATE
  SONORA_MODEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME model_session_file COMMAND test_model_session_file)

# Session templates (ADR-0030): what a template keeps and drops, read as a
# session file, and a new session made from one.
add_executable(test_model_session_template tests/test_session_template.cpp)
target_link_libraries(test_model_session_template PRIVATE sonora_model_audited)
add_test(NAME model_session_template COMMAND test_model_session_template)

# A template browser's entry (ADR-0146): category and newer-than-build.
add_executable(test_session_template_info tests/test_session_template_info.cpp)
target_link_libraries(test_session_template_info PRIVATE sonora_model_audited)
add_test(NAME test_session_template_info COMMAND test_session_template_info)

# The template list (ADR-0146 §1): one category level, version from the head.
add_executable(test_session_template_list tests/test_session_template_list.cpp)
target_link_libraries(test_session_template_list PRIVATE sonora_model_audited)
add_test(NAME test_session_template_list COMMAND test_session_template_list)

# Plugin inserts (ADR-0012 6): operations, undo under O1, refusals.
add_executable(test_model_inserts tests/test_inserts.cpp)
target_link_libraries(test_model_inserts PRIVATE sonora_model_audited)
add_test(NAME model_inserts COMMAND test_model_inserts)

add_executable(test_model_sends tests/test_sends.cpp)
target_link_libraries(test_model_sends PRIVATE sonora_model_audited)
add_test(NAME model_sends COMMAND test_model_sends)
# Output routing and aux solo (ADR-0024).
add_executable(test_model_routing tests/test_routing.cpp)
target_link_libraries(test_model_routing PRIVATE sonora_model_audited)
add_test(NAME model_routing COMMAND test_model_routing)
# Hardware output paths (ADR-0060).
add_executable(test_model_output_paths tests/test_output_paths.cpp)
target_link_libraries(test_model_output_paths PRIVATE sonora_model_audited)
add_test(NAME model_output_paths COMMAND test_model_output_paths)
# Direct hardware outputs (ADR-0273).
add_executable(test_model_direct_hw_outputs tests/test_direct_hw_outputs.cpp)
target_link_libraries(test_model_direct_hw_outputs PRIVATE sonora_model_audited)
add_test(NAME model_direct_hw_outputs COMMAND test_model_direct_hw_outputs)
# Relink a missing source (ADR-0301).
add_executable(test_model_relink_source tests/test_relink_source.cpp)
target_link_libraries(test_model_relink_source PRIVATE sonora_model_audited)
add_test(NAME model_relink_source COMMAND test_model_relink_source)
# Aux and Master inserts (ADR-0244).
add_executable(test_model_strip_inserts tests/test_strip_inserts.cpp)
target_link_libraries(test_model_strip_inserts PRIVATE sonora_model_audited)
add_test(NAME model_strip_inserts COMMAND test_model_strip_inserts)
# Side-chain keys (ADR-0058).
add_executable(test_model_insert_key tests/test_insert_key.cpp)
target_link_libraries(test_model_insert_key PRIVATE sonora_model_audited)
add_test(NAME model_insert_key COMMAND test_model_insert_key)
# Record Safe (ADR-0245).
add_executable(test_model_record_safe tests/test_record_safe.cpp)
target_link_libraries(test_model_record_safe PRIVATE sonora_model_audited)
add_test(NAME model_record_safe COMMAND test_model_record_safe)
# The strip filters (ADR-0371).
add_executable(test_model_track_filters tests/test_track_filters.cpp)
target_link_libraries(test_model_track_filters PRIVATE sonora_model_audited)
target_compile_definitions(test_model_track_filters PRIVATE
  SONORA_MODEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME model_track_filters COMMAND test_model_track_filters)
# The strip's input trim and phase switch (ADR-0387).
add_executable(test_model_input_stage tests/test_input_stage.cpp)
target_link_libraries(test_model_input_stage PRIVATE sonora_model_audited)
add_test(NAME model_input_stage COMMAND test_model_input_stage)
# Aux return and Master automation modes (ADR-0027 §10, format 37).
add_executable(test_model_strip_automation_mode tests/test_strip_automation_mode.cpp)
target_link_libraries(test_model_strip_automation_mode PRIVATE sonora_model_audited)
add_test(NAME model_strip_automation_mode COMMAND test_model_strip_automation_mode)
# The session key and the tuners that follow it (ADR-0247).
add_executable(test_model_session_key tests/test_session_key.cpp)
target_link_libraries(test_model_session_key PRIVATE sonora_model_audited)
add_test(NAME model_session_key COMMAND test_model_session_key)
# Session format 36: volume lanes become offsets on the fader (ADR-0373).
add_executable(test_model_automation_migrate_36 tests/test_automation_migrate_36.cpp)
target_link_libraries(test_model_automation_migrate_36 PRIVATE sonora_model_audited)
add_test(NAME model_automation_migrate_36 COMMAND test_model_automation_migrate_36)
# The click strip (ADR-0355).
add_executable(test_model_click_bus tests/test_click_bus.cpp)
target_link_libraries(test_model_click_bus PRIVATE sonora_model_audited)
add_test(NAME model_click_bus COMMAND test_model_click_bus)
# The tuner's key values per format, VST3 by the measured table (ADR-0294).
add_executable(test_model_key_follow_vst3 tests/test_key_follow_vst3.cpp)
target_include_directories(test_model_key_follow_vst3 PRIVATE src)
target_link_libraries(test_model_key_follow_vst3 PRIVATE sonora_model_audited)
add_test(NAME model_session_key_vst3 COMMAND test_model_key_follow_vst3)
# What a new insert starts with, against the processors' own parameter tables.
add_executable(test_model_insert_start tests/test_insert_start.cpp)
target_link_libraries(test_model_insert_start PRIVATE sonora_model_audited)
target_compile_definitions(test_model_insert_start PRIVATE SONORA_NATIVE_DIR="${CMAKE_SOURCE_DIR}/plugins/native")
add_test(NAME model_insert_start COMMAND test_model_insert_start)
# What a plug-in plays only for whoever listens is not saved (ADR-0396).
add_executable(test_model_audition_params tests/test_audition_params.cpp)
target_link_libraries(test_model_audition_params PRIVATE sonora_model_audited)
add_test(NAME model_audition_params COMMAND test_model_audition_params)
# Automation lanes and modes (ADR-0027).
add_executable(test_model_automation tests/test_automation.cpp)
target_link_libraries(test_model_automation PRIVATE sonora_model_audited)
add_test(NAME model_automation COMMAND test_model_automation)
# A whole-lane clear is one undo step (ADR-0372).
add_executable(test_model_automation_clear tests/test_automation_clear.cpp)
target_link_libraries(test_model_automation_clear PRIVATE sonora_model_audited)
add_test(NAME model_automation_clear COMMAND test_model_automation_clear)
# Take lanes and swipe comping (ADR-0031).
add_executable(test_model_comping tests/test_comping.cpp)
target_link_libraries(test_model_comping PRIVATE sonora_model_audited)
add_test(NAME model_comping COMMAND test_model_comping)
# Swipe over a target inside a crossfade is refused whole (ADR-0031).
add_executable(test_model_comp_crossfade_refusal tests/test_comp_crossfade_refusal.cpp)
target_link_libraries(test_model_comp_crossfade_refusal PRIVATE sonora_model_audited)
add_test(NAME model_comp_crossfade_refusal COMMAND test_model_comp_crossfade_refusal)
# Track Freeze, Commit and Process Selection (ADR-0051).
add_executable(test_model_render_in_place tests/test_render_in_place.cpp)
target_link_libraries(test_model_render_in_place PRIVATE sonora_model_audited)
add_test(NAME model_render_in_place COMMAND test_model_render_in_place)
# Track structure: delete, duplicate (ADR-0023).
add_executable(test_model_tracks tests/test_tracks.cpp)
target_link_libraries(test_model_tracks PRIVATE sonora_model_audited)
add_test(NAME model_tracks COMMAND test_model_tracks)
# VCA masters and folders (ADR-0048).
add_executable(test_model_vcas_folders tests/test_vcas_folders.cpp)
target_link_libraries(test_model_vcas_folders PRIVATE sonora_model_audited)
add_test(NAME model_vcas_folders COMMAND test_model_vcas_folders)
# Mix and edit groups (ADR-0041).
add_executable(test_model_groups tests/test_groups.cpp)
target_link_libraries(test_model_groups PRIVATE sonora_model_audited)
target_compile_definitions(test_model_groups PRIVATE
  SONORA_MODEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME model_groups COMMAND test_model_groups)

# Aux buses in groups, and bus colours (format 38).
add_executable(test_model_bus_groups tests/test_bus_groups.cpp)
target_link_libraries(test_model_bus_groups PRIVATE sonora_model_audited)
add_test(NAME model_bus_groups COMMAND test_model_bus_groups)

add_executable(test_model_groups_overlap tests/test_groups_overlap.cpp)
target_link_libraries(test_model_groups_overlap PRIVATE sonora_model_audited)
add_test(NAME model_groups_overlap COMMAND test_model_groups_overlap)

add_executable(test_model_groups_overlap_file tests/test_groups_overlap_file.cpp)
target_link_libraries(test_model_groups_overlap_file PRIVATE sonora_model_audited)
target_compile_definitions(test_model_groups_overlap_file PRIVATE
  SONORA_MODEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME model_groups_overlap_file COMMAND test_model_groups_overlap_file)

# Clip gain: SetRegionGain, the source-frame gain line, codec and undo window.
add_executable(test_model_clip_gain tests/test_clip_gain.cpp)
target_link_libraries(test_model_clip_gain PRIVATE sonora_model_audited)
add_test(NAME model_clip_gain COMMAND test_model_clip_gain)
# Clip groups, loops and the sample edits' SetRegionSources (ADR-0052).
add_executable(test_model_clip_groups tests/test_clip_groups.cpp)
target_link_libraries(test_model_clip_groups PRIVATE sonora_model_audited)
add_test(NAME model_clip_groups COMMAND test_model_clip_groups)
# Playlists per track: new, duplicate, choose, rename, delete unused (ADR-0026).
add_executable(test_model_playlists tests/test_playlists.cpp)
target_link_libraries(test_model_playlists PRIVATE sonora_model_audited)
add_test(NAME model_playlists COMMAND test_model_playlists)
# SetPlaylistRegions, Sync Tracks' whole-playlist edit (ADR-0353 Decision 5).
add_executable(test_model_playlist_regions tests/test_playlist_regions.cpp)
target_link_libraries(test_model_playlist_regions PRIVATE sonora_model_audited)
add_test(NAME model_playlist_regions COMMAND test_model_playlist_regions)
# A file whose crossfades are out of order opens, sorted, with a repair.
add_executable(test_model_crossfade_order tests/test_crossfade_order.cpp)
target_link_libraries(test_model_crossfade_order PRIVATE sonora_model_audited)
add_test(NAME model_crossfade_order COMMAND test_model_crossfade_order)

add_executable(test_model_random_edits tests/test_random_edits.cpp)
target_link_libraries(test_model_random_edits PRIVATE sonora_model_audited)
add_test(NAME model_random_edits COMMAND test_model_random_edits)

# The replication format: the op codec and Document/Replica (ADR-0009 §2).
add_executable(test_model_replication tests/test_replication.cpp)
target_link_libraries(test_model_replication PRIVATE sonora_model_audited)
target_compile_definitions(test_model_replication PRIVATE
  SONORA_MODEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME model_replication COMMAND test_model_replication)

# Compound operations (ADR-0009 update 2026-10-14).
add_executable(test_model_compound tests/test_compound.cpp)
target_link_libraries(test_model_compound PRIVATE sonora_model_audited)
add_test(NAME model_compound COMMAND test_model_compound)

# Plans (ADR-0038): diff preview, partial acceptance, one compound undo.
add_executable(test_model_plan tests/test_plan.cpp)
target_link_libraries(test_model_plan PRIVATE sonora_model_audited)
add_test(NAME model_plan COMMAND test_model_plan)

# A plug-in preset load is one undo step, values included (ADR-0393).
add_executable(test_model_preset_step tests/test_preset_step.cpp)
target_link_libraries(test_model_preset_step PRIVATE sonora_model_audited)
add_test(NAME model_preset_step COMMAND test_model_preset_step)

# Range-local validation (BACKLOG Track 2 item 8), audited member by member.
add_executable(test_model_local_edit tests/test_local_edit.cpp)
target_link_libraries(test_model_local_edit PRIVATE sonora_model_audited)
add_test(NAME model_local_edit COMMAND test_model_local_edit)

# MusicalMap (ADR-0014 §2, brain/specs/midi.md §2): exact conversions, bounds,
# negative rounding, the batch API, bars|beats.
add_executable(test_model_musical_map tests/test_musical_map.cpp)
target_link_libraries(test_model_musical_map PRIVATE sonora_model_audited)
add_test(NAME model_musical_map COMMAND test_model_musical_map)

# What MusicalMap costs against the control thread's 10 ms; run by hand,
# numbers in the M-1 PR.
add_executable(measure_musical_map tests/measure_musical_map.cpp)
target_link_libraries(measure_musical_map PRIVATE sonora_model)

# What a compound costs on a long playlist; run by hand, numbers in ADR-0009.
add_executable(measure_compound tests/measure_compound.cpp)
target_link_libraries(measure_compound PRIVATE sonora_model)

# MIDI in the model (ADR-0014 M-1): track kinds, MIDI regions as windows onto
# shared sequences, the timebase tag, the MIDI operations, the undo window.
add_executable(test_model_midi tests/test_midi.cpp)
target_link_libraries(test_model_midi PRIVATE sonora_model_audited)
add_test(NAME model_midi COMMAND test_model_midi)

# ADR-0015 §1, §2, §4, §5: canonical chunks, undo and the budget per chunk,
# the window's chunk table in parts, a Load in parts.
add_executable(test_model_midi_chunks tests/test_midi_chunks.cpp)
target_link_libraries(test_model_midi_chunks PRIVATE sonora_model_audited)
add_test(NAME model_midi_chunks COMMAND test_model_midi_chunks)

# ADR-0014 Unverified 6 and ADR-0015 Unverified 2: dense MIDI against the
# file caps and the undo window, and open and save at the 2^24-entry
# target; run by hand, numbers in the PRs.
add_executable(measure_midi_session tests/measure_midi_session.cpp)
target_link_libraries(measure_midi_session PRIVATE sonora_model sonora_json sonora_sha256)

# MIDI sequences beside the session file (ADR-0015 §3): the .msq bytes, the
# decoder's refusals and a fuzz sweep, digests, and which files may go (O4).
add_executable(test_model_sequence_file tests/test_sequence_file.cpp)
target_link_libraries(test_model_sequence_file PRIVATE sonora_model_audited)
add_test(NAME model_sequence_file COMMAND test_model_sequence_file)

# Tempo operations (ADR-0050): set, ramp, scale, remove, meter.
add_executable(test_model_tempo_edit tests/test_tempo_edit.cpp)
target_link_libraries(test_model_tempo_edit PRIVATE sonora_model_audited)
add_test(NAME model_tempo_edit COMMAND test_model_tempo_edit)

# Arrangement sections (ADR-0116): copy and move a range marker as one Compound.
add_executable(test_model_arrangement tests/test_arrangement.cpp)
target_link_libraries(test_model_arrangement PRIVATE sonora_model_audited)
add_test(NAME model_arrangement COMMAND test_model_arrangement)

# The shared stereo-pair rule and the Combine/Split planner contract (ADR-0279).
add_executable(test_model_stereo_pair tests/test_stereo_pair.cpp)
target_link_libraries(test_model_stereo_pair PRIVATE sonora_model_audited)
add_test(NAME model_stereo_pair COMMAND test_model_stereo_pair)

# The real Combine / Split planner (ADR-0279 sections 3 to 5): undo
# exactness, split then combine, each refusal, balance, member counts.
add_executable(test_model_stereo_combine tests/test_stereo_combine.cpp)
target_link_libraries(test_model_stereo_combine PRIVATE sonora_model_audited)
add_test(NAME model_stereo_combine COMMAND test_model_stereo_combine)

# The Automation Dip planner's contract (ADR-0363 section 1): refusals.
add_executable(test_model_automation_dip tests/test_automation_dip.cpp)
target_link_libraries(test_model_automation_dip PRIVATE sonora_model_audited)
add_test(NAME model_automation_dip COMMAND test_model_automation_dip)

# Range nudge/drag and range clip gain planners (ADR-0363 sections 4, 5):
# alignment across tracks, edge splits, gain inside the range only, undo.
add_executable(test_model_range_shift tests/test_range_shift.cpp)
target_link_libraries(test_model_range_shift PRIVATE sonora_model_audited)
add_test(NAME model_range_shift COMMAND test_model_range_shift)
add_executable(test_model_range_clip_gain tests/test_range_clip_gain.cpp)
target_link_libraries(test_model_range_clip_gain PRIVATE sonora_model_audited)
add_test(NAME model_range_clip_gain COMMAND test_model_range_clip_gain)

# A track's input interface (ADR-0289, session format 32).
add_executable(test_model_input_unit tests/test_input_unit.cpp)
target_link_libraries(test_model_input_unit PRIVATE sonora_model_audited)
add_test(NAME model_input_unit COMMAND test_model_input_unit)
# The rack session builder's output opens with the real loader (G4 finding:
# monitor_bus.inserts = [] was refused). Needs python3; skipped without it.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
  add_executable(session_load_check tests/session_load_check.cpp)
  target_link_libraries(session_load_check PRIVATE sonora_model_audited)
  add_test(NAME model_rack_session_open
           COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/rack_session_open.py
                   $<TARGET_FILE:session_load_check>
                   ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/v39-current.sonora)
endif()

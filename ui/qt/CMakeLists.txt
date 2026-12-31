# The Qt 6 interface (ADR-0006, ADR-0007 §1). The only module that may include
# Qt, and nothing depends on it.
#
# Optional by construction: the engine's build container and CI have no Qt,
# and they must stay green. Without Qt 6 this directory says so once and adds
# nothing; tools/build-ui.sh builds and tests it in the sonora-ui image.
#
# Dynamically linked against the system Qt, never statically (ADR-0006,
# LGPL-3.0). Modules used: Core, Gui, Qml, Quick (LGPL-3.0) and Test
# (LGPL-3.0, tests only).

option(SONORA_BUILD_UI "Build the Qt interface when Qt 6 is available" ON)
if(NOT SONORA_BUILD_UI)
  message(STATUS "ui/qt: SONORA_BUILD_UI is off; sonora-ui not built")
  return()
endif()

# 6.7 for QSGTextNode (scene-graph text in the timeline and rulers) and
# QFont::Tag (tabular figures). Debian trixie ships 6.8.
# Network (qtbase) for the update check's edge only (ADR-0344).
# ShaderTools (qsb) bakes the faceplate finish shader (shaders/); without it
# the faceplates draw their finish on a Canvas, as they did before.
find_package(Qt6 6.7 QUIET COMPONENTS Core Gui Qml Quick Test Network OPTIONAL_COMPONENTS ShaderTools)
if(NOT Qt6_FOUND)
  message(STATUS "ui/qt: Qt 6.7+ (Core Gui Qml Quick Test Network) not found; sonora-ui and its tests are skipped")
  return()
endif()
message(STATUS "ui/qt: building sonora-ui against Qt ${Qt6_VERSION}")

# The interface is a stack of libraries by domain, so that a change rebuilds
# the library it is in and the ones above it, and the micro-build gate
# (tools/micro_targets.py) runs only the tests that link them. Each links what
# it uses and nothing above it; sonora_ui_qt, at the end, links them all for
# the app and the tests that load the real QML.
#
#   sonora_ui_core     the Qt-free base: engine adapter, key router, meters'
#                      model, time formats, fader taper, the timeline document
#   sonora_ui_edit     the Edit window's logic, Qt-free: EditController,
#                      clipboard, automation and strip-silence edits, the
#                      timeline scene, the live take, the importer
#   sonora_ui_inserts  the insert and send controllers, Qt-free
#   sonora_ui_shell    ShellModel and what it carries: Qt keys, meter item,
#                      render path, refusal page, measurement
#   sonora_ui_session  SessionModel and its files, preferences, window layouts,
#                      transport model, scene item, import model
#   sonora_ui_mixer    the Mix window's models: mix, sends, inserts, loudness
#   sonora_ui_qml      the QML resources and register_types.h
#
# The Qt-free ones are kept free of Qt on purpose: they are what common/model
# and M7 touch, and what a test can check without a display. They link no Qt.
set(SONORA_UI_QT_LIBS Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick)

function(sonora_ui_library name)
  cmake_parse_arguments(A "QT" "" "SOURCES" ${ARGN})
  add_library(${name} STATIC ${A_SOURCES})
  target_include_directories(${name} PUBLIC src)
  if(A_QT)
    set_target_properties(${name} PROPERTIES AUTOMOC ON)
    target_link_libraries(${name} PUBLIC ${SONORA_UI_QT_LIBS})
  endif()
endfunction()

sonora_ui_library(sonora_ui_core SOURCES
  src/engine_adapter.h
  src/model_access.h
  src/theme.h
  src/hw_outputs.h src/hw_outputs.cpp
  src/channel_names.h src/channel_names.cpp
  src/control_adapter.h src/control_adapter.cpp src/control_adapter_monitor.cpp
  src/meter_model.h src/meter_model.cpp
  src/key_router.h src/key_router.cpp
  src/keymap_profiles.h src/keymap_profiles.cpp
  src/timeline_document.h src/timeline_document.cpp
  src/synthetic_session.h src/synthetic_session.cpp
  src/replica_document.h src/replica_document.cpp
  src/peak_source.h src/peak_source.cpp
  src/fine_peak_source.h src/fine_peak_source.cpp src/fine_wave_cache.h src/fine_wave_cache.cpp
  src/time_format.h src/time_format.cpp
  src/fader_taper.h src/fader_taper.cpp
  src/group_mix.h src/group_mix.cpp
  src/bass_mono_curve.h src/bass_mono_curve.cpp
  src/stereo_lock_layout.h src/stereo_lock_layout.cpp
  src/mastering2_layout.h src/mastering2_layout.cpp
)
# FakeEngine: the engine behind the adapter when no real one is running,
# and in the tests (control_adapter.h).
target_link_libraries(sonora_ui_core PUBLIC sonora_base sonora_keymap sonora_model sonora_api sonora_api_fake sonora_audiofile)

sonora_ui_library(sonora_ui_edit SOURCES
  src/edit_controller.h src/edit_controller.cpp src/edit_controller_detail.h
  src/edit_gestures.cpp src/edit_group_link.cpp src/edit_group_gestures.cpp
  src/edit_loop_handle.h src/edit_loop_handle.cpp
  src/view_tool_gestures.cpp
  src/edit_separate.cpp
  src/edit_clipboard_ops.cpp src/edit_submit.cpp
  src/edit_shuffle_submit.cpp
  src/edit_fade_plan.cpp
  src/edit_session_import.cpp
  src/edit_fades.cpp
  src/edit_automation_dip.h src/edit_automation_dip.cpp src/range_targets.h src/range_targets.cpp
  src/edit_range_edits.cpp src/edit_shift_extend.cpp src/edit_range_transfer.cpp src/edit_region_drag.cpp
  src/tool_modes.h src/edit_tool_modes.cpp
  src/edit_selection.h src/edit_drag.h src/edit_picks.cpp src/edit_picks_transfer.cpp src/edit_picks_edits.cpp
  src/edit_fade_dialog.cpp
  src/edit_crossfade_drag.cpp
  src/edit_history_mix.cpp
  src/edit_track_filters.cpp src/edit_input_stage.cpp
  src/edit_tracks.cpp src/edit_tracks_new.cpp src/new_tracks_spec.h src/new_tracks_spec.cpp
  src/edit_playlists.cpp
  src/edit_clipboard.h src/edit_clipboard.cpp
  src/edit_markers.cpp
  src/bounce_range_markers.h src/bounce_range_markers.cpp
  src/edit_view_scroll.cpp src/edit_zoom_anchor.cpp
  src/edit_navigation.h src/edit_navigation.cpp
  src/edit_selection_extend.cpp src/edit_clip_mute.cpp src/edit_range_clean.cpp src/edit_clip_fades.cpp
  src/clip_edges.h src/clip_edges.cpp
  src/edit_arrangement.cpp
  src/edit_names.cpp
  src/edit_vcas.cpp
  src/edit_groups.cpp
  src/edit_group_list.cpp
  src/edit_bus_groups.cpp
  src/edit_track_selection.cpp
  src/edit_tracks_multi.cpp
  src/edit_clip_gain.cpp src/clip_gain_geometry.h src/edit_clip_gain_drag.cpp src/edit_mark.cpp
  src/edit_tempo.cpp
  src/edit_clip_groups.cpp
  src/strip_silence.h src/strip_silence.cpp
  src/edit_strip_silence.cpp
  src/automation_edit.h src/automation_edit.cpp src/automation_follow.cpp src/automation_detail.h
  src/edit_automation.cpp src/edit_automation_clear.cpp src/edit_automation_drag.cpp src/edit_lane_scale.cpp
  src/lane_scale.h src/lane_scale.cpp
  src/edit_comping.cpp
  src/comping_demo.h src/comping_demo.cpp
  src/live_take.h src/live_take.cpp
  src/take_folder_view.h src/take_folder_view.cpp
  src/timeline_scene.h src/timeline_scene.cpp src/timeline_scene_draw.h src/timeline_waves.cpp src/timeline_curves.cpp src/timeline_scene_gain.cpp src/timeline_rulers.cpp src/timeline_scene_autolane.h src/timeline_scene_autolane.cpp src/timeline_scene_range_ghost.h src/timeline_scene_range_ghost.cpp src/missing_hatch.h src/missing_hatch.cpp
  src/audio_importer.h src/audio_importer.cpp
)
if(NOT TARGET sonora_ui_edit_tools)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/edit_tools ${CMAKE_BINARY_DIR}/ui/edit_tools)
endif()
# common/session_files for the mark Import Audio holds while it writes
# (session_writers.h).
target_link_libraries(sonora_ui_edit PUBLIC sonora_ui_core sonora_ui_edit_tools sonora_session_files)

sonora_ui_library(sonora_ui_inserts SOURCES
  src/insert_controller.h src/insert_controller.cpp src/insert_controller_strips.cpp src/insert_controller_chain.cpp src/new_insert_params.h src/new_insert_params.cpp
  src/insert_start_values.h src/insert_start_values.cpp
  src/insert_controller_presets.cpp src/insert_preset_view.h src/insert_preset_view.cpp
  src/insert_chooser.cpp src/plugin_groups.h src/plugin_groups.cpp
  src/insert_key_controller.h src/insert_key_controller.cpp
  src/insert_chain_move.h src/insert_chain_move.cpp
  src/insert_param_text.h src/insert_param_text.cpp
  src/insert_param_range.h src/insert_param_range.cpp
  src/insert_fresh_params.h src/insert_fresh_params.cpp
  src/insert_editor_controller.h src/insert_editor_controller.cpp
  src/insert_graphs.h src/insert_graphs.cpp
  src/send_controller.h src/send_controller.cpp
  # Here, not in the mixer: sonora_ui_finishertips needs them too, and
  # sonora_ui_masterconsole the slot files.
  src/trim_text.h src/trim_text.cpp src/trim_role.h src/trim_role.cpp src/trim_files.h src/trim_files.cpp
)
target_link_libraries(sonora_ui_inserts PUBLIC sonora_ui_core sonora_presets)

sonora_ui_library(sonora_ui_shell QT SOURCES
  src/shell_model.h src/shell_model.cpp
  src/qt_keys.h src/qt_keys.cpp
  src/text_focus.h src/text_focus.cpp
  src/meter_item.h src/meter_item.cpp
  src/strip_peaks.h src/strip_peaks.cpp
  src/goniometer_item.h src/goniometer_item.cpp
  src/bass_mono_curve_item.h src/bass_mono_curve_item.cpp
  src/stereo_lock_meter_item.h src/stereo_lock_meter_item.cpp src/stereo_lock_math.h src/stereo_lock_math.cpp
  src/meter_scale_object.h src/meter_scale_object.cpp
  src/icon_item.h src/icon_item.cpp
  src/render_path.h src/render_path.cpp
  src/measure.h src/measure.cpp
  src/refusal_page.h src/refusal_page.cpp
  src/engine_wait.h src/engine_wait.cpp
  src/boot_splash.h src/boot_splash.cpp src/click_relay.h src/startup_reveal.h src/startup_reveal.cpp
  src/loading_progress.h src/loading_progress.cpp
  src/loading_model.h src/loading_model.cpp
  src/theme_object.h
  src/capture.h
  src/bounce_outcome.h src/bounce_outcome.cpp
  src/bounce_reveal.h src/bounce_reveal.cpp
  src/shell_model_bounce_result.cpp
  src/shell_model_bounce_speed.cpp
)
target_link_libraries(sonora_ui_shell PUBLIC sonora_ui_core)
# bounce_reveal.cpp: Show in file manager over the session bus; without QtDBus
# the file is not selected and the folder is opened instead.
find_package(Qt6 QUIET COMPONENTS DBus)
if(TARGET Qt6::DBus)
  target_link_libraries(sonora_ui_shell PRIVATE Qt6::DBus)
  target_compile_definitions(sonora_ui_shell PRIVATE SONORA_UI_HAS_DBUS)
endif()
# Only measure.cpp uses it, for per-thread CPU time (ADR-0008 V5).
target_link_libraries(sonora_ui_shell PRIVATE sonora_platform)
# engine_wait.cpp: the kiosk attaches a SocketEngine once the engine answers.
target_link_libraries(sonora_ui_shell PRIVATE sonora_client)

sonora_ui_library(sonora_ui_session QT SOURCES
  src/session_files.h src/session_files.cpp
  src/session_listing.h src/session_listing.cpp
  src/paste_bring_in.h src/paste_bring_in.cpp
  src/window_layouts.h src/window_layouts.cpp
  src/track_views.h src/track_views.cpp src/track_row_geometry.h src/track_view_heights.cpp
  src/track_view_model.h src/track_view_model.cpp src/track_views_follow.h
  src/track_selection_targets.h src/track_selection_targets.cpp
  src/preferences.h src/preferences.cpp
  src/audio_device_controls.h src/audio_device_controls.cpp
  src/audio_output_controls.h src/audio_output_controls.cpp
  src/automatch_preference.h src/automatch_preference.cpp
  src/folder_picker.h src/folder_picker.cpp
  src/transport_prefs.h src/transport_prefs.cpp
  src/import_model.h src/import_model.cpp
  src/session_import_model.h src/session_import_model.cpp
  src/session_import_adapters.h src/session_import_adapters.cpp
  src/foreign_import_model.h src/foreign_import_model.cpp
  src/file_portal.h src/file_portal.cpp
  src/transport_model.h src/transport_model.cpp
  src/transport_varispeed.h src/transport_varispeed.cpp
  src/roll_drag.h src/roll_drag.cpp
  src/scene_item.h src/scene_item.cpp
  src/session_model.h src/session_model.cpp src/session_model_support.h
  src/session_new.cpp
  src/session_rate_switch.h src/session_rate_switch.cpp
  src/engine_tracks_link.h src/engine_tracks_link.cpp
  src/io_names.h src/io_names.cpp
  src/io_setup_model.h src/io_setup_model.cpp src/io_setup_paths.cpp
  src/session_model_commands.cpp
  src/session_model_commands_track.cpp src/session_model_stereo.cpp src/session_model_new_tracks.cpp
  src/session_model_track_groups.cpp src/session_model_strips.cpp
  src/session_model_unused_tracks.cpp src/unused_tracks.h src/unused_tracks.cpp
  src/session_model_commands_clip.cpp
  src/session_model_commands_fades.cpp
  src/session_model_commands_dip.cpp
  src/session_model_commands_clear.cpp
  src/session_model_commands_range.cpp
  src/session_model_commands_timeline.cpp
  src/half_speed_play.h src/half_speed_play.cpp
  src/warp_controller.h src/warp_controller.cpp
  src/session_model_tool_modes.cpp
  src/session_model_commands_comping.cpp
  src/session_model_commands_edit.cpp
  src/session_model_commands_app.cpp
  src/session_model_panels.cpp src/session_model_markers.cpp
  src/session_model_bounce.cpp src/session_model_bounce_range.cpp src/bounce_range.h src/bounce_range.cpp
  src/edit_arrangement_session.cpp
  src/session_model_state.cpp
  src/implicit_solo.h src/implicit_solo.cpp
  src/session_model_gestures.cpp
  src/session_model_lane_scale.cpp src/session_model_guides.cpp
  src/session_model_hscroll.cpp
  src/session_model_save.cpp
  src/session_model_open.cpp src/session_model_listing.cpp
  src/session_model_restore.cpp
  src/session_restore.cpp
  src/unsaved_offer.h src/unsaved_offer.cpp
  src/autosave_stamp.cpp
  src/session_model_templates.cpp
  src/session_model_mix.cpp
  src/edit_preferences.cpp
)
target_link_libraries(sonora_ui_session PUBLIC sonora_ui_edit sonora_ui_shell sonora_session_files
  sonora_interchange)
# The desktop portal probe (file_portal.cpp); without QtDBus it answers no and
# the panel keeps its own browser.
find_package(Qt6 QUIET COMPONENTS DBus)
if(TARGET Qt6::DBus)
  target_link_libraries(sonora_ui_session PRIVATE Qt6::DBus)
  target_compile_definitions(sonora_ui_session PRIVATE SONORA_UI_HAS_DBUS)
endif()

sonora_ui_library(sonora_ui_mixer QT SOURCES
  src/mix_model.h src/mix_model.cpp
  src/strip_peaks_follow.h
  src/track_filter_model.h src/track_filter_model.cpp
  src/mix_vcas.cpp
  src/mix_groups.cpp
  src/mix_hold.cpp
  src/mix_lane_faders.cpp
  src/send_model.h src/send_model.cpp src/send_model_aux.cpp
  src/strip_solo.h src/strip_solo.cpp
  src/pdc_text.h src/pdc_text.cpp
  src/insert_shortcuts.h src/insert_shortcuts.cpp
  src/insert_model.h src/insert_model.cpp src/insert_model_detail.h src/insert_model_panel.cpp src/insert_model_telemetry.cpp src/insert_model_browser.cpp src/insert_model_editor.cpp src/insert_model_params.cpp src/insert_model_graphs.cpp src/insert_model_layout.cpp src/insert_model_presets.cpp src/insert_panel_lists.h src/insert_panel_lists.cpp
  src/band_text.h src/band_text.cpp src/band_view.h src/band_view.cpp src/insert_model_bands.cpp
  src/trim_view.h src/trim_view.cpp src/trim_learn.cpp src/insert_model_trim.cpp src/drum_kit_panel.h src/drum_kit_panel.cpp
  src/cabinet_catalog_map.h src/cabinet_catalog_map.cpp src/plugin_faceplate.h src/plugin_faceplate.cpp src/plugin_face_racks.cpp src/plugin_face_racks_more.cpp src/plugin_face_racks_rest.cpp src/plugin_face_marks.h src/plugin_face_marks.cpp src/insert_model_faceplate.cpp src/insert_model_strip_units.cpp
  src/panel_layout.h src/panel_layout.cpp src/panel_settings_qt.h src/panel_settings_qt.cpp
  src/loudness_model.h src/loudness_model.cpp
  src/step_sequencer_model.h src/step_sequencer_model.cpp
  src/plugin_favourites.h src/plugin_favourites.cpp
  src/plugin_manager_model.h src/plugin_manager_model.cpp
)
# Split into stems (ADR-0223): the dialog's controller and the real importer.
if(NOT TARGET sonora_ui_stems)
  # The portable build (ADR-0071) never reaches the root's ui/stems hook.
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/stems ${CMAKE_BINARY_DIR}/ui/stems)
endif()
# Two or more audio interfaces (ADR-0289): the panel's model, its words and the
# hookup to the engine link and the session.
sonora_ui_library(sonora_ui_interfaces QT SOURCES
  src/interface_text.h src/interface_text.cpp
  src/interfaces_model.h src/interfaces_model.cpp
  src/interfaces_hookup.h src/interfaces_hookup.cpp
)
target_link_libraries(sonora_ui_interfaces PUBLIC sonora_ui_core sonora_ui_session sonora_ui_shell)
sonora_ui_library(sonora_ui_stemsplit QT SOURCES
  src/stem_split_controller.h src/stem_split_controller.cpp
  src/stem_track_importer.h src/stem_track_importer.cpp
)
target_link_libraries(sonora_ui_stemsplit PUBLIC sonora_ui_edit sonora_ui_stems)

# Note Pitch panel entry (ADR-0143): the controller that opens the panel from
# the Edit window. Only where ui/pitch is configured (the Linux build); the
# panel itself is ui/pitch/qt, which is Qt-free.
if(TARGET sonora_ui_pitch_panel)
  sonora_ui_library(sonora_ui_pitchentry QT SOURCES
    src/pitch_panel_view.h src/pitch_panel_view.cpp
    src/pitch_panel_controller.h src/pitch_panel_controller.cpp
    src/pitch_panel_gestures.cpp
    src/pitch_panel_timing.cpp
    src/pitch_align_sources.h src/pitch_align_sources.cpp
    src/pitch_panel_tracks.cpp
    src/pitch_tuned_tracks.h src/pitch_tuned_tracks.cpp
    src/pitch_panel_hookup.h src/pitch_panel_hookup.cpp
    src/pitch_take_audio.h src/pitch_take_audio.cpp
  )
  target_link_libraries(sonora_ui_pitchentry PUBLIC sonora_ui_pitch_panel sonora_ui_edit sonora_ui_session)
endif()

target_link_libraries(sonora_ui_mixer PUBLIC sonora_ui_session sonora_ui_inserts sonora_stepseq sonora_drumkit sonora_cabinets)

# The notification toasts, the bell and its popover: one feed over the held
# notices and the status line.
sonora_ui_library(sonora_ui_notify QT SOURCES src/notification_feed.h src/notification_feed.cpp)

# The loop browser (ADR-0163): its model over the catalog interfaces only.
sonora_ui_library(sonora_ui_loops QT SOURCES
  src/loop_browser_model.h src/loop_browser_model.cpp
  src/loop_sources.h src/loop_sources.cpp
  src/loop_audition.h src/loop_audition.cpp
)
target_link_libraries(sonora_ui_loops PUBLIC sonora_loops_scan sonora_api)
# Its wiring onto the session: the importer-backed Insert and the host that
# main() attaches (the audition and the scan are above, with no session).
sonora_ui_library(sonora_ui_loophost QT SOURCES
  src/loop_inserter.h src/loop_inserter.cpp
  src/loop_browser_host.h src/loop_browser_host.cpp
)
target_link_libraries(sonora_ui_loophost PUBLIC sonora_ui_loops sonora_ui_session)

# The QML files are listed as sources so that the micro-build gate maps a QML
# change to this library and to the tests that load it, not to the whole UI.
set(SONORA_UI_QML_FILES
  qml/Main.qml qml/EditMenu.qml qml/MenuList.qml qml/MenuRow.qml qml/SetupMenu.qml qml/TrackMenu.qml qml/MenuPopup.qml qml/FileMenu.qml qml/PlaylistMenu.qml qml/SButton.qml qml/KindBadge.qml qml/TrackHeader.qml qml/TrackHeightEdge.qml qml/HeaderFader.qml qml/HeaderPan.qml qml/TrackHeightMenu.qml qml/AutomationLaneScaleMenu.qml qml/HeaderCell.qml qml/HeaderInserts.qml qml/PitchMarker.qml qml/ClipContextMenu.qml qml/MarkerContextMenu.qml qml/MarkerTimeField.qml qml/CompactToolbar.qml qml/ToolbarCounter.qml qml/ToolIconButton.qml qml/ToolbarDropdown.qml qml/ToolbarOverflow.qml qml/DropoutBadge.qml qml/Tip.qml qml/GroupIconButton.qml qml/WindowEdges.qml
  qml/TransportWindow.qml qml/EditWindow.qml qml/EditRulers.qml qml/SampleEditBar.qml qml/RollDragArea.qml
  qml/MixWindow.qml qml/MixToolbar.qml qml/MixOrder.qml qml/MixViewBar.qml qml/StripsWheel.qml qml/MixVcaStrips.qml qml/InsertDragLayer.qml qml/InsertSlotMenu.qml qml/StripScrollBar.qml qml/EditHScrollBar.qml qml/MiddleDragPan.qml qml/ScrollFrame.qml qml/DialogColumn.qml qml/OverlayWatch.qml qml/WheelShield.qml qml/ChannelStrip.qml qml/StripSections.qml qml/StripMeterSection.qml qml/FaderScale.qml qml/FaderCap.qml qml/FaderCaption.qml qml/StripPan.qml qml/StripTagRow.qml qml/StripGainReadout.qml qml/StripNamePlate.qml qml/SectionHeader.qml qml/InsertSlot.qml qml/PluginBrowser.qml
  qml/InsertPanel.qml qml/FaceplateView.qml qml/FaceplateHeads.qml qml/FaceHeadShelf.qml qml/FaceHeadOff.qml qml/FaceHeadPartsVoiceList.qml qml/FaceHeadPartsShell.qml qml/FaceHeadPartsFront.qml qml/FaceHeadPartsPlate.qml qml/FaceHeadPartsKnob.qml qml/FaceHeadPartsChannelMark.qml qml/FaceHeadPartsJack.qml qml/FaceHeadPartsLamp.qml qml/FaceHeadPartsRocker.qml qml/FaceHeadPartsHeader.qml qml/FaceHeadRazor.qml qml/FaceHeadBrass.qml qml/FaceHeadCrownHead.qml qml/FaceHeadAnvil.qml qml/FaceHeadChime.qml qml/FaceHeadBulwark.qml qml/FaceHeadForge.qml qml/FaceHeadEmber.qml qml/FaceHeadApex.qml qml/FaceplateCabs.qml qml/FaceCabFront.qml qml/FaceCabPlate.qml qml/FaceCabCurve.qml qml/FaceCabRig.qml qml/FaceCabAdvanced.qml qml/FaceCabChoice.qml qml/FaceCabPush.qml qml/FaceCabBar.qml qml/FaceplateDehum.qml qml/FaceplateDrumTrigger.qml qml/FaceDrumHitStrip.qml qml/FaceDrumSegments.qml qml/FaceDrumMix.qml qml/FaceDrumKitRow.qml qml/FaceDrumButton.qml qml/FaceDrumKnob.qml qml/FaceBridge.qml qml/FaceHelp.js qml/FacePanel.qml qml/FaceKnob.qml qml/FaceToggle.qml qml/FaceButtons.qml qml/FaceSelector.qml qml/FaceVu.qml qml/FaceTwinBars.qml qml/FaceBandStrip.qml qml/FaceTriggerBar.qml qml/FaceReadout.qml qml/FaceBassMonoCurve.qml qml/FaceResonanceCurve.qml qml/FaceRiderFader.qml qml/FaceTunerWindow.qml qml/FaceImagerWindow.qml qml/FaceplateStereoLock.qml qml/FaceStereoLockStrip.qml qml/FaceStereoLockMarker.qml qml/FaceStereoLockSwitch.qml qml/FaceplateMastering2.qml qml/FaceMastering2.js qml/FaceMastering2Button.qml qml/FaceMastering2Choice.qml qml/FaceMastering2Cell.qml qml/FaceMastering2Tile.qml qml/FaceMastering2Stage.qml qml/FaceMastering2Deck.qml qml/FaceStereoLockChoice.qml qml/FaceStereoLockKnob.qml qml/FaceStereoLockEditor.qml qml/FaceplateLume.qml qml/FaceplateTalon.qml qml/FaceplateAurea.qml qml/FaceAureaMid.qml qml/FaceplateTape.qml qml/FaceplateEcho.qml qml/FaceplateRack.qml qml/FaceTyper.qml qml/FaceMeterSelect.qml qml/TrimPanel.qml qml/FinisherTipsPanel.qml qml/BandPanel.qml qml/BandStrip.qml qml/BandHandle.qml qml/BandColumn.qml qml/BandGrBar.qml qml/InsertParamSection.qml qml/InsertParamCell.qml qml/ChoiceDropDown.qml qml/ChoiceSegments.qml qml/Knob.qml qml/PitchDial.qml qml/Fader.qml qml/MeterBar.qml qml/LevelMeter.qml qml/PluginLevelMeters.qml qml/CurveView.qml qml/FrequencyResponseView.qml qml/GraphNode.qml qml/GraphDynamic.qml qml/BandDynamicsView.qml qml/TransferCurveView.qml qml/HarmonicsView.qml qml/ShapeView.qml qml/DecayView.qml qml/InsertShapeGraphs.qml qml/GraphFrame.qml qml/InsertTelemetry.qml qml/GainReductionMeter.qml qml/GainReductionHistory.qml qml/SpectrumAnalyzer.qml qml/ValueField.qml qml/RefusalPage.qml qml/EngineWaitPage.qml qml/LoadingCard.qml qml/LoadingOverlay.qml qml/SplashWindow.qml qml/SoloButton.qml qml/RecordArmButton.qml qml/UndoHistoryWindow.qml
  qml/FaceDualKnob.qml qml/FaceplateConsoleEq.qml qml/FaceConsoleResponse.qml qml/FaceLitButton.qml qml/FaceLadder.qml qml/FaceChain.qml qml/FaceplateChannel.qml qml/FaceChannelKnob.qml qml/FaceChannelLabel.qml qml/ConsoleSkin.qml qml/InsertSlotMarks.qml qml/StripChannelView.qml qml/FaceChannelFilters.qml qml/FaceChannelCurve.qml qml/FaceChannelEq.qml qml/FaceChannelDynamics.qml
  qml/MemoryLocationsWindow.qml qml/CounterField.qml qml/EventListWindow.qml qml/LatencyWindow.qml qml/BounceWindow.qml qml/BounceActions.qml qml/BounceChoice.qml qml/BounceFileBlock.qml qml/BounceSourceBlock.qml qml/BounceStemsBlock.qml qml/BounceRangeBlock.qml qml/BounceLoudnessBlock.qml qml/BounceModeBlock.qml qml/BounceResult.qml qml/BounceDropoutOption.qml qml/PreferencesWindow.qml qml/PreferencesOutput.qml qml/WindowConfigsWindow.qml qml/ClipGainPanel.qml qml/FadesDialog.qml qml/AutomationDipDialog.qml qml/NewGroupDialog.qml qml/GroupsList.qml qml/GroupMenu.qml qml/BusMenu.qml qml/GroupTags.qml qml/StripsPopup.qml qml/EditGroupDialog.qml qml/FadeCurvePreview.qml qml/TempoPanel.qml qml/WarpPanelHost.qml qml/SessionKeyPanel.qml qml/IoSetupWindow.qml qml/InputPicker.qml qml/TrackInputButton.qml qml/TrackOutputButton.qml qml/Hint.qml qml/NewSessionDialog.qml qml/OpenSessionPanel.qml qml/RestoredStrip.qml
  qml/SendSlot.qml qml/SendWindow.qml qml/SendChooser.qml qml/AuxStrip.qml qml/VcaStrip.qml qml/FolderCard.qml qml/AutomationModeButton.qml qml/ViewToolButtons.qml qml/RecordButton.qml qml/ImportPanel.qml qml/ImportSessionPanel.qml qml/ForeignImportPanel.qml qml/LoudnessPanel.qml qml/LoudnessScreen.qml qml/VarispeedField.qml
  qml/PluginManager.qml qml/KeyChooser.qml qml/TrackListWindow.qml qml/StepSequencer.qml qml/TakeFolder.qml qml/LoopBrowser.qml qml/StemSplitDialog.qml
  qml/EditorStatusBanner.qml qml/FolderPickerPanel.qml qml/NewTracksDialog.qml qml/DeleteTracksConfirm.qml qml/InputOfferBar.qml qml/UnsavedOfferBar.qml
  qml/NotificationToast.qml qml/NotificationCenter.qml qml/StatusChip.qml qml/NotificationIndicators.qml qml/NotificationLayer.qml
  qml/Hint.qml qml/InputPicker.qml qml/TrackInputButton.qml qml/TrackOutputButton.qml
  qml/InterfacesPanel.qml qml/InterfacesNotices.qml
  qml/ToneMatchWindow.qml qml/ToneMatchReference.qml qml/ToneMatchMeterRow.qml qml/ChainStepCard.qml
  qml/AiWindows.qml qml/MixBalanceWindow.qml qml/MixBalanceTarget.qml qml/MixBalanceReport.qml qml/MixBalanceCards.qml
  qml/GuitarRebuildWindow.qml qml/GuitarRebuildReference.qml qml/GuitarRebuildResults.qml
  qml/GuitarLayerWindow.qml qml/GuitarLayerLane.qml qml/GuitarLayerShape.qml
  qml/RootMapWindow.qml qml/RootMapStrip.qml
  qml/DrumKitWindow.qml qml/DrumKitBrowser.qml qml/DrumKitHitList.qml qml/DrumKitList.qml
  qml/DrumKitSongPane.qml qml/DrumKitSaveBar.qml
  qml/MixBalanceLevels.qml qml/MixBalanceChip.qml qml/MixBalanceBandRow.qml qml/MixBalanceMetricRow.qml
  qml/MasterAssistantWindow.qml qml/MasterTargetBlock.qml qml/MasterDiagnosis.qml qml/MasterCostPanel.qml
  qml/MasterChainCard.qml qml/MasterChip.qml
  qml/VocalGlueWindow.qml qml/VocalGlueSeat.qml qml/VocalGlueHarmony.qml qml/VocalGlueFeatureRow.qml
  qml/VocalGlueSlider.qml qml/VocalGlueStepper.qml qml/SyncTracksWindow.qml
  qml/SyncDrumsRow.qml qml/SyncDrumsPanel.qml qml/SyncTracksAdvancedRow.qml qml/SheetGrips.qml
  qml/SyncStepSetup.qml qml/SyncStepDrums.qml qml/SyncStepReview.qml qml/SyncStepDone.qml
  qml/ToneMatchChainResults.qml qml/ToneMatchModeBlock.qml qml/ToneMatchFitProgress.qml qml/ToneMatchTierBadge.qml
  qml/ToneMatchTierResult.qml qml/ToneMatchToneTab.qml qml/ToneMatchLibraryTab.qml qml/ToneMatchLibraryRow.qml qml/ToneMatchShelf.qml qml/InsertLibraryPicker.qml qml/MissingModelsDialog.qml qml/ToneMatchDrumBlock.qml
  qml/AboutWindow.qml qml/PluginHelpDialog.qml qml/PluginHelpControls.qml qml/PluginHelpButton.qml qml/PresetBar.qml
  qml/UpdateStatusRow.qml qml/PreferencesUpdates.qml qml/UpdateFirstRunNotice.qml
)
# The About window's model (ADR-0343): common/version beside the engine's
# about.get answer; the licence and the credits as resources.
sonora_ui_library(sonora_ui_about QT SOURCES src/about_model.h src/about_model.cpp)
target_link_libraries(sonora_ui_about PUBLIC sonora_ui_shell PRIVATE sonora_version sonora_api)
qt_add_resources(sonora_ui_about sonora_about_texts
  PREFIX /sonora
  BASE ${PROJECT_SOURCE_DIR}
  FILES ${PROJECT_SOURCE_DIR}/LICENSE
)
qt_add_resources(sonora_ui_about sonora_about_credits
  PREFIX /sonora
  FILES about/CREDITS.txt
)

# The help of the native plug-ins (the "?" on the insert panel): one JSON and one
# circuit drawing per processor, from docs/plugins, compiled in so the help is on
# the stick. The same JSON feeds the public site (sonoraos.web.app).
sonora_ui_library(sonora_ui_pluginhelp QT SOURCES src/plugin_help_model.h src/plugin_help_model.cpp)
file(GLOB SONORA_PLUGIN_HELP_FILES CONFIGURE_DEPENDS
  ${PROJECT_SOURCE_DIR}/docs/plugins/help/*.json ${PROJECT_SOURCE_DIR}/docs/plugins/circuits/*.svg)
qt_add_resources(sonora_ui_pluginhelp sonora_plugin_help
  PREFIX /sonora/plugin-help
  BASE ${PROJECT_SOURCE_DIR}/docs/plugins
  FILES ${SONORA_PLUGIN_HELP_FILES}
)

# The native plug-ins' factory presets (ADR-0393): one presets.json beside each
# processor's sources, found by name, so a plug-in gains presets by adding its
# file and editing no list here. Compiled in, as the help is.
sonora_ui_library(sonora_ui_pluginpresets QT SOURCES src/plugin_preset_files.h src/plugin_preset_files.cpp)
target_link_libraries(sonora_ui_pluginpresets PUBLIC sonora_presets_disk PRIVATE sonora_platform)
file(GLOB SONORA_PLUGIN_PRESET_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/plugins/native/*/presets.json)
qt_add_resources(sonora_ui_pluginpresets sonora_plugin_presets
  PREFIX /sonora/plugin-presets
  BASE ${PROJECT_SOURCE_DIR}/plugins/native
  FILES ${SONORA_PLUGIN_PRESET_FILES}
)

# The update check (ADR-0344): the network edge (QNetworkAccessManager on a
# thread of its own), the model behind Preferences > Updates and the About
# line, and its wiring. Only the interface links Qt6::Network; the engine
# never does.
sonora_ui_library(sonora_ui_update_core QT SOURCES
  src/update_model.h src/update_model.cpp
  src/update_fetch_qt.h src/update_fetch_qt.cpp
  src/update_settings_qt.h src/update_settings_qt.cpp
  src/update_service_qt.h src/update_service_qt.cpp)
target_link_libraries(sonora_ui_update_core PUBLIC sonora_update Qt6::Network)
# One window: a session opened from the desktop goes to the one that runs.
sonora_ui_library(sonora_ui_instance QT SOURCES
  src/instance_link.h src/instance_link.cpp src/instance_host.h src/instance_host.cpp)
target_link_libraries(sonora_ui_instance PUBLIC sonora_ui_session Qt6::Network)
sonora_ui_library(sonora_ui_update QT SOURCES src/update_host.h src/update_host.cpp)
target_link_libraries(sonora_ui_update PUBLIC sonora_ui_update_core sonora_ui_session PRIVATE sonora_version)

# AS Loudness window (ADR-0354, slice C): its QML, in the same qrc as the rest.
list(APPEND SONORA_UI_QML_FILES
  qml/loudness/AlarmLedRow.qml qml/loudness/AsLoudnessFaceplate.qml qml/loudness/BalanceBar.qml
  qml/loudness/CorrelationNeedle.qml qml/loudness/DynamicsGraphView.qml qml/loudness/GoniometerView.qml
  qml/loudness/LedBarMeter.qml qml/loudness/LedFigure.qml qml/loudness/LoudnessHistogramView.qml
  qml/loudness/LoudnessMonitorWindow.qml qml/loudness/MonitorBinding.qml
  qml/loudness/MonitorSourceSelector.qml qml/loudness/PlateLabel.qml
  qml/loudness/BalanceScale.qml qml/loudness/CurvePlot.qml qml/loudness/DifferencePlot.qml
  qml/loudness/ReferenceList.qml qml/loudness/ReferenceView.qml
  qml/loudness/ShareStackPlot.qml)
# The strip filters' row (ADR-0371).
list(APPEND SONORA_UI_QML_FILES qml/StripFilters.qml qml/StripFilterKnob.qml qml/StripInputStage.qml
  qml/HeaderConsole.qml qml/TimelineGuides.qml qml/PeakReadout.qml qml/AuxPan.qml qml/MasterMonitorRow.qml)
sonora_ui_library(sonora_ui_qml QT SOURCES
  src/qml_resources.cpp src/register_types.h ${SONORA_UI_QML_FILES})
set_source_files_properties(${SONORA_UI_QML_FILES} PROPERTIES HEADER_FILE_ONLY ON)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_pluginhelp sonora_ui_pluginpresets sonora_ui_about sonora_ui_update sonora_ui_interfaces sonora_ui_mixer sonora_ui_loops sonora_ui_loophost sonora_ui_stemsplit sonora_ui_notify)
qt_add_resources(sonora_ui_qml sonora_qml
  PREFIX /sonora
  FILES ${SONORA_UI_QML_FILES}
)
# The faceplate finish (brushed metal, hammer, matte grain), baked for every
# graphics API by qsb. QML reads it as qrc:/sonora/shaders/<name>.frag.qsb.
if(Qt6ShaderTools_FOUND)
  qt_add_shaders(sonora_ui_qml sonora_face_shaders
    PREFIX /sonora/shaders
    BASE shaders
    FILES shaders/face_finish.frag)
else()
  message(STATUS "ui/qt: Qt ShaderTools not found; faceplates keep the Canvas finish")
endif()
# The toolbar's SVGs (ui/qt/icons, ADR-0250); QML reaches them as ../icons/x.svg.
file(GLOB SONORA_UI_ICON_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS icons/*.svg)
qt_add_resources(sonora_ui_qml sonora_icons
  PREFIX /sonora
  FILES ${SONORA_UI_ICON_FILES}
)
# The launch window's artwork (qml/SplashWindow.qml).
qt_add_resources(sonora_ui_qml sonora_art
  PREFIX /sonora
  FILES assets/splash.png
)

include(live_loops.cmake)

# What the app and the tests that load the real QML link: everything.
add_library(sonora_ui_qt INTERFACE)
target_link_libraries(sonora_ui_qt INTERFACE sonora_ui_qml)


# Precompiled headers: the Qt headers nearly every Qt translation unit pulls
# in, parsed once per library. Only the libraries that use Qt get them, so the
# Qt-free ones still fail to compile if they reach for Qt. OFF when a ccache
# launcher is not told to cache them (ccache runs the real compiler, and so
# loses its cache, on a precompiled header unless sloppiness has pch_defines).
# Default OFF: measured on this stack (-j8, no ccache) the three Qt libraries
# took 133 s with it and 77 s without, the PCH being built in series before each
# library's units.
option(SONORA_UI_PCH "Precompile the common Qt headers of the ui/qt libraries" OFF)
if(SONORA_UI_PCH AND CMAKE_CXX_COMPILER_LAUNCHER MATCHES "ccache"
   AND NOT "$ENV{CCACHE_SLOPPINESS}" MATCHES "pch_defines")
  message(STATUS "ui/qt: ccache without CCACHE_SLOPPINESS=pch_defines,time_macros; precompiled headers off")
  set(SONORA_UI_PCH OFF)
endif()
if(SONORA_UI_PCH)
  foreach(lib sonora_ui_shell sonora_ui_session sonora_ui_mixer)
    target_precompile_headers(${lib} PRIVATE
      <QObject> <QString> <QStringList> <QList> <QVariant> <QVariantList> <QVariantMap>
      <QHash> <QPointF> <QRectF> <QColor>
      <algorithm> <functional> <memory> <optional> <string> <utility> <vector>)
  endforeach()
endif()
# The screenshot scenes register themselves (scenes/screenshot_scene.h): in
# the executable, not the static library, where the linker would drop a file
# nothing names; and globbed, so a new scene is a new file and nothing else.
file(GLOB SONORA_UI_SCENES CONFIGURE_DEPENDS src/scenes/*.cpp)
add_executable(sonora-ui src/main.cpp src/app_options.h src/app_options.cpp src/demo_session.h src/demo_session.cpp src/engine_link.h src/engine_link.cpp src/run_modes.h src/run_modes.cpp src/loading_hookup.h src/loading_hookup.cpp src/profile_driver.h src/profile_driver.cpp
               ${SONORA_UI_SCENES})
# ui/client: the socket to the real engine (M7). FakeEngine stays for when
# none is running, and for the tests.
target_link_libraries(sonora-ui PRIVATE sonora_ui_qt sonora_ui_instance sonora_client sonora_platform sonora_audiofile
                      sonora_version)
if(TARGET sonora_ui_pitchentry)
  target_link_libraries(sonora-ui PRIVATE sonora_ui_pitchentry)
endif()
install(TARGETS sonora-ui RUNTIME DESTINATION bin)
# The profiles the Keys menu offers; keymap_profiles.h finds them beside bin/.
install(DIRECTORY ${PROJECT_SOURCE_DIR}/keymaps/ DESTINATION share/sonora/keymaps
        FILES_MATCHING PATTERN "*.json")

# --- tests ------------------------------------------------------------------
# Headless. test_meter_model and test_qt_keys need no display at all;
# test_shell loads the real QML on the offscreen platform and drives it with
# key events, without rendering a frame.
add_executable(test_ui_meter_model tests/test_meter_model.cpp)
target_link_libraries(test_ui_meter_model PRIVATE sonora_ui_core)
add_test(NAME ui_meter_model COMMAND test_ui_meter_model)

# The notification feed: coalescing, info expiry, held errors, dismiss.
add_executable(test_ui_notification_feed tests/test_notification_feed.cpp)
target_link_libraries(test_ui_notification_feed PRIVATE sonora_ui_notify)
add_test(NAME ui_notification_feed COMMAND test_ui_notification_feed)

# ADR-0210: the nudge value's conversion, cycling and FollowGrid (ADR-0149).
add_executable(test_ui_nudge_value tests/test_nudge_value.cpp)
target_link_libraries(test_ui_nudge_value PRIVATE sonora_ui_core)
add_test(NAME ui_nudge_value COMMAND test_ui_nudge_value)

# ADR-0364: the automation lane's window, grid, snap, zoom and fit.
add_executable(test_ui_lane_scale tests/test_lane_scale.cpp)
target_link_libraries(test_ui_lane_scale PRIVATE sonora_ui_edit)
add_test(NAME ui_lane_scale COMMAND test_ui_lane_scale)

# AS Bass Mono's curve window: the response against the plan's formulas.
add_executable(test_ui_bass_mono_curve tests/test_bass_mono_curve.cpp)
target_link_libraries(test_ui_bass_mono_curve PRIVATE sonora_ui_core)
add_test(NAME ui_bass_mono_curve COMMAND test_ui_bass_mono_curve)

# AS Stereo Lock's faceplate numbers (telemetry order, ribbon, meter maths).
add_executable(test_ui_stereo_lock_layout tests/test_stereo_lock_layout.cpp)
target_link_libraries(test_ui_stereo_lock_layout PRIVATE sonora_ui_core)
add_test(NAME ui_stereo_lock_layout COMMAND test_ui_stereo_lock_layout)

# ADR-0364: a drag through EditController snaps and honours the window; the
# dragged lane is drawn in its own layer.
add_executable(test_ui_automation_drag_snap tests/test_automation_drag_snap.cpp)
target_link_libraries(test_ui_automation_drag_snap PRIVATE sonora_ui_edit)
add_test(NAME ui_automation_drag_snap COMMAND test_ui_automation_drag_snap)

# ADR-0377: the waveform per device pixel, and the waves kept across a
# selection change, without a window.
add_executable(test_ui_render_dpr tests/test_render_dpr.cpp)
target_link_libraries(test_ui_render_dpr PRIVATE sonora_ui_edit)
add_test(NAME ui_render_dpr COMMAND test_ui_render_dpr)

# ADR-0377 §5: the waveform from the samples between 4 and 64 frames a pixel.
add_executable(test_ui_fine_zoom tests/test_fine_zoom.cpp)
target_link_libraries(test_ui_fine_zoom PRIVATE sonora_ui_core)
add_test(NAME ui_fine_zoom COMMAND test_ui_fine_zoom)

# ADR-0377 §1-2: what each gesture rebuilds, counted, on 24 tracks.
add_executable(test_ui_render_budget tests/test_render_budget.cpp)
target_link_libraries(test_ui_render_budget PRIVATE sonora_ui_session)
add_test(NAME ui_render_budget COMMAND test_ui_render_budget)
set_tests_properties(ui_render_budget PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(test_ui_timeline_drag_layer tests/test_timeline_drag_layer.cpp)
target_link_libraries(test_ui_timeline_drag_layer PRIVATE sonora_ui_edit)
add_test(NAME ui_timeline_drag_layer COMMAND test_ui_timeline_drag_layer)

add_executable(test_ui_keys tests/test_qt_keys.cpp)
target_link_libraries(test_ui_keys PRIVATE sonora_ui_shell)
target_compile_definitions(test_ui_keys PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_keys COMMAND test_ui_keys)
set_tests_properties(ui_keys PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Edit and Mix logic, without Qt: model operations and undo, gestures
# and keys into operations, zoom and scroll mapping, the fader taper, time
# formats, and which rectangle covers which pixel.
add_executable(test_ui_edit tests/test_edit.cpp)
# common/session_files stands in for the engine behind ModelDocument
# (tests/engine_saver.h); the interface itself does not link it.
target_link_libraries(test_ui_edit PRIVATE sonora_ui_session sonora_session_files)
target_compile_definitions(test_ui_edit PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_edit COMMAND test_ui_edit)

# FilePeakSource: the Edit window reads the overview files, builds a missing
# one off the GUI thread, and says when a source is not readable.
add_executable(test_ui_file_peaks tests/test_file_peaks.cpp)
target_link_libraries(test_ui_file_peaks PRIVATE sonora_ui_core sonora_audiofile)
add_test(NAME ui_file_peaks COMMAND test_ui_file_peaks)

add_executable(test_view_tools tests/test_view_tools.cpp)
target_link_libraries(test_view_tools PRIVATE sonora_ui_edit Qt6::Gui)
add_test(NAME test_view_tools COMMAND test_view_tools)
set_tests_properties(test_view_tools PROPERTIES LABELS ui ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# A click never scrolls and Zoom keeps the centre (ADR-0374).
add_executable(test_ui_edit_click_scroll tests/test_edit_click_scroll.cpp)
target_link_libraries(test_ui_edit_click_scroll PRIVATE sonora_ui_edit Qt6::Gui)
add_test(NAME ui_edit_click_scroll COMMAND test_ui_edit_click_scroll)
set_tests_properties(ui_edit_click_scroll PROPERTIES LABELS ui ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(test_ui_edit_zoom_anchor tests/test_edit_zoom_anchor.cpp)
target_link_libraries(test_ui_edit_zoom_anchor PRIVATE sonora_ui_edit Qt6::Gui)
add_test(NAME ui_edit_zoom_anchor COMMAND test_ui_edit_zoom_anchor)
set_tests_properties(ui_edit_zoom_anchor PROPERTIES LABELS ui ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(test_ui_strip_silence tests/test_strip_silence.cpp)
target_link_libraries(test_ui_strip_silence PRIVATE sonora_ui_edit Qt6::Gui)
add_test(NAME ui_strip_silence COMMAND test_ui_strip_silence)
set_tests_properties(ui_strip_silence PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
set_tests_properties(ui_edit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The take being recorded, drawn growing on the armed tracks' lanes.
add_executable(test_ui_live_take tests/test_live_take.cpp)
target_link_libraries(test_ui_live_take PRIVATE sonora_ui_session)
add_test(NAME ui_live_take COMMAND test_ui_live_take)
set_tests_properties(ui_live_take PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Take-folder collapsed view state (ADR-0159).
add_executable(test_ui_take_folder_view tests/test_take_folder_view.cpp)
target_link_libraries(test_ui_take_folder_view PRIVATE sonora_ui_session)
add_test(NAME ui_take_folder_view COMMAND test_ui_take_folder_view)
set_tests_properties(ui_take_folder_view PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Automation lanes (ADR-0027): the operations a gesture is built into, the
# lane rows, the mouse and Edit-command paths, and what the timeline draws.
add_executable(test_ui_automation tests/test_automation.cpp)
target_link_libraries(test_ui_automation PRIVATE sonora_ui_edit)
add_test(NAME ui_automation COMMAND test_ui_automation)

# Cut, Copy, Paste, Duplicate and Clear as compounds, at the member limit
# and one past it, and Shuffle refused; then the Edit menu in the real QML.
add_executable(test_ui_clipboard tests/test_clipboard.cpp)
target_link_libraries(test_ui_clipboard PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_clipboard PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_clipboard COMMAND test_ui_clipboard)

# A focused, editable text field owns the keys without calling
# setTextEntry (the mixer's bus name typed commands); read-only does not.
add_executable(test_ui_text_field_keys tests/test_text_field_keys.cpp)
target_link_libraries(test_ui_text_field_keys PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_text_field_keys PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_text_field_keys COMMAND test_ui_text_field_keys)
set_tests_properties(ui_text_field_keys PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Paste across sessions as SessionModel wires it, over real folders.
add_executable(test_ui_paste_wiring tests/test_paste_wiring.cpp)
target_link_libraries(test_ui_paste_wiring PRIVATE sonora_ui_session)
add_test(NAME ui_paste_wiring COMMAND test_ui_paste_wiring)
set_tests_properties(ui_paste_wiring PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
set_tests_properties(ui_clipboard PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The loop handle drag: 2.4 lengths lays two repeats as one undo step; Esc none.
add_executable(test_ui_loop_handle tests/test_loop_handle.cpp)
target_link_libraries(test_ui_loop_handle PRIVATE sonora_ui_edit)
add_test(NAME ui_loop_handle COMMAND test_ui_loop_handle)

# The Undo History window: its rows and jumps over the document's history,
# then the window in the real QML, opened from the Edit menu.
add_executable(test_ui_undo_history tests/test_undo_history.cpp)
target_link_libraries(test_ui_undo_history PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_undo_history PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_undo_history COMMAND test_ui_undo_history)
set_tests_properties(ui_undo_history PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Markers and the Memory Locations window: add, recall, clear, the Markers
# ruler, then the dialog, the window and the ruler in the real QML.
add_executable(test_ui_markers tests/test_markers.cpp)
target_link_libraries(test_ui_markers PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_markers PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_markers COMMAND test_ui_markers)
set_tests_properties(ui_markers PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Sections in Memory Locations: Move to / Copy to as one Compound, the
# refusal held in the window (ADR-0116).
add_executable(test_ui_arrangement tests/test_arrangement_ui.cpp)
target_link_libraries(test_ui_arrangement PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_arrangement PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_arrangement COMMAND test_ui_arrangement)
set_tests_properties(ui_arrangement PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The automation Event List and Snapshot: the lane's points listed, edited and
# deleted, the strip's value written at the insertion point, then the window
# in the real QML.
add_executable(test_ui_event_list tests/test_event_list.cpp)
target_link_libraries(test_ui_event_list PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_event_list PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_event_list COMMAND test_ui_event_list)
set_tests_properties(ui_event_list PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Track menu (ADR-0023): new, duplicate, delete, move, their refusals
# before sending, then the menu, a header's right-click and the New Tracks
# dialog in the real QML.
add_executable(test_ui_tracks tests/test_tracks.cpp)
target_link_libraries(test_ui_tracks PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_tracks PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_tracks COMMAND test_ui_tracks)
set_tests_properties(ui_tracks PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Track > Combine to Stereo / Split to Mono (ADR-0279): enablement per
# selection and capability, the ids sent, the refusal held.
add_executable(test_ui_tracks_stereo tests/test_tracks_stereo.cpp)
target_link_libraries(test_ui_tracks_stereo PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_tracks_stereo PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_tracks_stereo COMMAND test_ui_tracks_stereo)
set_tests_properties(ui_tracks_stereo PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The New Tracks dialog and the confirmed multi-delete (ADR-0274): the row
# spec, the input rule, rows as one undo step, the per-input action, a range
# delete and the dialog in the real QML.
add_executable(test_ui_new_tracks tests/test_new_tracks.cpp)
target_link_libraries(test_ui_new_tracks PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_new_tracks PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_new_tracks COMMAND test_ui_new_tracks)
set_tests_properties(ui_new_tracks PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The New Tracks rows combination by combination, with the shared input
# picker, the Out chooser's sections, the inline refusals and the keys.
add_executable(test_ui_new_tracks_rows tests/test_new_tracks_rows.cpp)
target_link_libraries(test_ui_new_tracks_rows PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_new_tracks_rows PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_new_tracks_rows COMMAND test_ui_new_tracks_rows)
set_tests_properties(ui_new_tracks_rows PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The playlist selector (ADR-0026): new, duplicate, choose, rename, delete
# unused, a take's armed track refused a switch, then the real QML.
add_executable(test_ui_playlists tests/test_playlists.cpp)
target_link_libraries(test_ui_playlists PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_playlists PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_playlists COMMAND test_ui_playlists)
set_tests_properties(ui_playlists PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Names and colours (ADR-0023, update of 2026-11-02): rename a track or a
# region, a palette colour per track and per region, kept through a move;
# then the real QML: the double-clicks, the Name dialog, the palette.
add_executable(test_ui_fade_tool tests/test_fade_tool.cpp)
target_link_libraries(test_ui_fade_tool PRIVATE sonora_ui_session Qt6::Test)
target_compile_definitions(test_ui_fade_tool PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_fade_tool COMMAND test_ui_fade_tool)
set_tests_properties(ui_fade_tool PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The profiling session (plan ui.render_performance): its load and its digest.
add_executable(test_ui_synthetic_session tests/test_synthetic_session.cpp)
target_link_libraries(test_ui_synthetic_session PRIVATE sonora_ui_core)
add_test(NAME ui_synthetic_session COMMAND test_ui_synthetic_session)

# Automation Dip (ADR-0363): range_targets, the controller's one-Compound dip,
# its held notices and the automation.dip commands.
add_executable(test_ui_automation_dip tests/test_automation_dip.cpp)
target_link_libraries(test_ui_automation_dip PRIVATE sonora_ui_session Qt6::Test)
add_test(NAME ui_automation_dip COMMAND test_ui_automation_dip)
set_tests_properties(ui_automation_dip PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Clear button of an automation lane and Clear All Automation on Track
# (ADR-0372): whole lane, one undo step, refused while a writing mode rolls.
add_executable(test_ui_automation_clear tests/test_automation_clear.cpp)
target_link_libraries(test_ui_automation_clear PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_automation_clear COMMAND test_ui_automation_clear)
set_tests_properties(ui_automation_clear PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Range nudge, drag, clip gain and cut/copy on every range target (ADR-0363
# sections 4 to 6): one undo each, picked tracks honoured, MIDI left alone.
add_executable(test_ui_range_edits tests/test_range_edits.cpp)
target_link_libraries(test_ui_range_edits PRIVATE sonora_ui_session)
add_test(NAME ui_range_edits COMMAND test_ui_range_edits)

# A range moved or copied to another track at the same time (ADR-0368): the
# drag, the commands' path and Cut-Down-Paste, one undo, refusals change nothing.
add_executable(test_ui_range_transfer tests/test_range_transfer.cpp)
target_link_libraries(test_ui_range_transfer PRIVATE sonora_ui_session)
add_test(NAME ui_range_transfer COMMAND test_ui_range_transfer)

# A whole clip dragged or copied to another track (ADR-0375), and the track
# reorder drop the edit and mix windows send.
add_executable(test_ui_edit_region_drag tests/test_edit_region_drag.cpp)
target_link_libraries(test_ui_edit_region_drag PRIVATE sonora_ui_session)
add_test(NAME ui_edit_region_drag COMMAND test_ui_edit_region_drag)
# Shift/Ctrl-click picks several clips; drag, delete and clipboard act on all.
add_executable(test_ui_multi_clip_select tests/test_multi_clip_select.cpp)
target_link_libraries(test_ui_multi_clip_select PRIVATE sonora_ui_session)
add_test(NAME ui_multi_clip_select COMMAND test_ui_multi_clip_select)
add_executable(test_ui_multi_clip_edits tests/test_multi_clip_edits.cpp)
target_link_libraries(test_ui_multi_clip_edits PRIVATE sonora_ui_session)
add_test(NAME ui_multi_clip_edits COMMAND test_ui_multi_clip_edits)
# Ctrl-picked tracks and several picked clips: every edit reaches all of them.
add_executable(test_ui_picked_track_edits tests/test_picked_track_edits.cpp)
target_link_libraries(test_ui_picked_track_edits PRIVATE sonora_ui_session)
add_test(NAME ui_picked_track_edits COMMAND test_ui_picked_track_edits)
# An Edit group links edits on the timeline (ADR-0287 section 2).
add_executable(test_ui_group_edit_link tests/test_group_edit_link.cpp)
target_link_libraries(test_ui_group_edit_link PRIVATE sonora_ui_session)
add_test(NAME ui_group_edit_link COMMAND test_ui_group_edit_link)
# Shift-click extends, a drag past the edge scrolls, the Zoomer zooms.
add_executable(test_ui_timeline_reach tests/test_timeline_reach.cpp)
target_link_libraries(test_ui_timeline_reach PRIVATE sonora_ui_session)
add_test(NAME ui_timeline_reach COMMAND test_ui_timeline_reach)
# Trim to Selection, Insert Silence, Mute Clip, whole-clip fades, Snap.
add_executable(test_ui_timeline_edits tests/test_timeline_edits.cpp)
target_link_libraries(test_ui_timeline_edits PRIVATE sonora_ui_session)
add_test(NAME ui_timeline_edits COMMAND test_ui_timeline_edits)
# The same keys through the window's registry, and the Warp panel's controller.
add_executable(test_ui_timeline_commands tests/test_timeline_commands.cpp)
target_link_libraries(test_ui_timeline_commands PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_timeline_commands COMMAND test_ui_timeline_commands)
set_tests_properties(ui_timeline_commands PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(test_ui_multi_clip_move tests/test_multi_clip_move.cpp)
target_link_libraries(test_ui_multi_clip_move PRIVATE sonora_ui_session)
add_test(NAME ui_multi_clip_move COMMAND test_ui_multi_clip_move)
add_executable(test_ui_midi_range_edits tests/test_midi_range_edits.cpp)
target_link_libraries(test_ui_midi_range_edits PRIVATE sonora_ui_session)
foreach(_case paste gap ranges only)
  add_test(NAME ui_midi_range_${_case} COMMAND test_ui_midi_range_edits ${_case})
endforeach()
add_executable(test_ui_track_reorder_drag tests/test_track_reorder_drag.cpp)
target_link_libraries(test_ui_track_reorder_drag PRIVATE sonora_ui_session)
add_test(NAME ui_track_reorder_drag COMMAND test_ui_track_reorder_drag)

# The Trim and Grabber sub-modes (ADR-0376): the seven commands, the key
# cycle, Stretch / Loop / Separation / Object drags, persistence.
add_executable(test_ui_tool_submodes tests/test_tool_submodes.cpp)
target_link_libraries(test_ui_tool_submodes PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_tool_submodes COMMAND test_ui_tool_submodes)
target_compile_definitions(test_ui_tool_submodes PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
set_tests_properties(ui_tool_submodes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(test_ui_tool_grab_modes tests/test_tool_grab_modes.cpp)
target_link_libraries(test_ui_tool_grab_modes PRIVATE sonora_ui_qt)
add_test(NAME ui_tool_grab_modes COMMAND test_ui_tool_grab_modes)
set_tests_properties(ui_tool_grab_modes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Fades, trim and consolidate on a selection of several tracks: one undo
# step, or a refusal that names the track (ui.editing.commands).
add_executable(test_ui_edit_multitrack tests/test_edit_multitrack.cpp)
target_link_libraries(test_ui_edit_multitrack PRIVATE sonora_ui_session)
add_test(NAME ui_edit_multitrack COMMAND test_ui_edit_multitrack)

# F and D/G when the selection or the insertion point reaches past the audio.
add_executable(test_ui_edit_fade_past_end tests/test_edit_fade_past_end.cpp)
target_link_libraries(test_ui_edit_fade_past_end PRIVATE sonora_ui_session)
add_test(NAME ui_edit_fade_past_end COMMAND test_ui_edit_fade_past_end)

add_executable(test_ui_clip_gain tests/test_clip_gain.cpp)
target_link_libraries(test_ui_clip_gain PRIVATE sonora_ui_session Qt6::Test)
target_compile_definitions(test_ui_clip_gain PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_clip_gain COMMAND test_ui_clip_gain)
set_tests_properties(ui_clip_gain PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The clip gain line in the hand and the marked point (ADR-0387): the drags,
# their undo steps, the magnet, free placement, and SessionModel's guides.
add_executable(test_ui_mark_and_gain tests/test_mark_and_gain.cpp)
target_link_libraries(test_ui_mark_and_gain PRIVATE sonora_ui_session)
add_test(NAME ui_mark_and_gain COMMAND test_ui_mark_and_gain)
set_tests_properties(ui_mark_and_gain PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Tempo editing (ADR-0050): set, ramp, scale, meter and remove as SetSettings,
# Undo Tempo on its own stack, the tempo.edit text, the tempo track scene.
add_executable(test_ui_tempo_edit tests/test_tempo_edit.cpp)
target_link_libraries(test_ui_tempo_edit PRIVATE sonora_ui_session Qt6::Test)
target_compile_definitions(test_ui_tempo_edit PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_tempo_edit COMMAND test_ui_tempo_edit)
set_tests_properties(ui_tempo_edit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The session key (ADR-0247): session.key asks, sets, clears and refuses;
# the AS Tuner's Key and Scale move with it.
add_executable(test_ui_session_key tests/test_session_key.cpp)
target_link_libraries(test_ui_session_key PRIVATE sonora_ui_session Qt6::Test)
add_test(NAME ui_session_key COMMAND test_ui_session_key)
set_tests_properties(ui_session_key PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Clip groups, loops and the sample edit request (ADR-0052).
add_executable(test_ui_clip_groups tests/test_clip_groups.cpp)
target_link_libraries(test_ui_clip_groups PRIVATE sonora_ui_session Qt6::Test)
add_test(NAME ui_clip_groups COMMAND test_ui_clip_groups)
set_tests_properties(ui_clip_groups PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(test_ui_names_colours tests/test_names_colours.cpp)
target_link_libraries(test_ui_names_colours PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_names_colours PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_names_colours COMMAND test_ui_names_colours)
set_tests_properties(ui_names_colours PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# VCA masters and folders (ADR-0048): the controller, the commands, a
# folder closed into one card, the real QML strips.
add_executable(test_ui_vcas tests/test_vcas.cpp)
target_link_libraries(test_ui_vcas PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_vcas COMMAND test_ui_vcas)
set_tests_properties(ui_vcas PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Mix and edit groups (ADR-0041): grouping, the group-aware fader, mute and
# solo as one compound, a ridden fader moving its group, the commands.
add_executable(test_ui_groups tests/test_groups.cpp)
target_link_libraries(test_ui_groups PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_groups PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_groups COMMAND test_ui_groups)
set_tests_properties(ui_groups PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Track names: click, Shift and Ctrl selection, the New Group dialog's
# command and OK, and a name drag reordering the selected tracks.
add_executable(test_ui_track_selection tests/test_track_selection.cpp)
target_link_libraries(test_ui_track_selection PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_track_selection COMMAND test_ui_track_selection)
set_tests_properties(ui_track_selection PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The Groups list: on/off, rename, colour, delete, and a group feeding a new
# aux bus by sends or by its members' outputs.
add_executable(test_ui_group_list tests/test_group_list.cpp)
target_link_libraries(test_ui_group_list PRIVATE sonora_ui_qt)
add_test(NAME ui_group_list COMMAND test_ui_group_list)
# Aux buses in groups from the controllers, and bus colours.
add_executable(test_ui_bus_groups tests/test_bus_groups.cpp)
target_link_libraries(test_ui_bus_groups PRIVATE sonora_ui_edit sonora_ui_inserts)
add_test(NAME ui_bus_groups COMMAND test_ui_bus_groups)
# Managing groups from Edit and Mix (ADR-0287): Edit Group, Show Only, the
# chips on strips and headers, a ride on a track in two groups.
add_executable(test_ui_group_manage tests/test_group_manage.cpp)
target_include_directories(test_ui_group_manage PRIVATE src)
target_link_libraries(test_ui_group_manage PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_group_manage COMMAND test_ui_group_manage)
set_tests_properties(ui_group_manage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Window configurations (ui.workflow.windows): the numbered slots, their file,
# Store and Recall in the real QML, and an empty slot refused and held.
add_executable(test_ui_window_layouts tests/test_window_layouts.cpp)
target_link_libraries(test_ui_window_layouts PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_window_layouts PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_window_layouts COMMAND test_ui_window_layouts)
set_tests_properties(ui_window_layouts PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Track view contract (ADR-0106): the commands and the per-session store.
add_executable(test_ui_track_views tests/test_track_views.cpp)
target_include_directories(test_ui_track_views PRIVATE src)
target_link_libraries(test_ui_track_views PRIVATE sonora_ui_qt)
add_test(NAME ui_track_views COMMAND test_ui_track_views)
# Track heights (ADR-0106): the geometry, the presets and commands through the
# model, the heights kept across runs, and the keys of the shipped profiles.
foreach(_t track_height_geometry track_height_presets track_height_persistence track_height_keymap)
  add_executable(test_ui_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_ui_${_t} PRIVATE src)
  target_link_libraries(test_ui_${_t} PRIVATE sonora_ui_qt)
  add_test(NAME ui_${_t} COMMAND test_ui_${_t})
  set_tests_properties(ui_${_t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
target_compile_definitions(test_ui_track_height_keymap PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")

# The Edit track header (usability pass 1, group E): a stereo region in two
# lanes from Medium height, and the track list's per-session Header chips.
add_executable(test_ui_edit_header tests/test_edit_header.cpp)
target_include_directories(test_ui_edit_header PRIVATE src)
target_link_libraries(test_ui_edit_header PRIVATE sonora_ui_qt)
add_test(NAME ui_edit_header COMMAND test_ui_edit_header)

# Setup > Latency (ADR-0019): the window over FakeEngine's wire, its
# measurement, its figure by hand, and refusals held in the window.
add_executable(test_ui_latency tests/test_latency.cpp)
target_link_libraries(test_ui_latency PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_latency PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_latency COMMAND test_ui_latency)
set_tests_properties(ui_latency PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# File > Bounce Mix (ui.mixer.bounce): the window over FakeEngine's wire, the
# argument its choices make, progress, the held notice and the held refusal.
add_executable(test_ui_bounce_window tests/test_bounce_window.cpp)
target_link_libraries(test_ui_bounce_window PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_bounce_window PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_bounce_window COMMAND test_ui_bounce_window)
set_tests_properties(ui_bounce_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Bounce Source and MP3 (ADR-0263): the chooser, source=/each= on the wire,
# offline-only for a bus or tracks, MP3 rows, the insert warning, the gate.
add_executable(test_ui_bounce_source tests/test_bounce_source.cpp)
target_link_libraries(test_ui_bounce_source PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_bounce_source COMMAND test_ui_bounce_source)
set_tests_properties(ui_bounce_source PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Bounce RANGE (ADR-0302): the plan of each choice, the dialog's default and
# refusals, start/end/preroll on the wire, the warm-up gated by the capability.
add_executable(test_ui_bounce_range tests/test_bounce_range.cpp)
target_link_libraries(test_ui_bounce_range PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_bounce_range COMMAND test_ui_bounce_range)
set_tests_properties(ui_bounce_range PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(test_ui_bounce_range_markers tests/test_bounce_range_markers.cpp)
target_link_libraries(test_ui_bounce_range_markers PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_bounce_range_markers COMMAND test_ui_bounce_range_markers)
set_tests_properties(ui_bounce_range_markers PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Bounce result (ADR-0306): its words, the checks before a path is opened, and
# the window with a clean file, with dropouts, stopped, and on an old engine.
add_executable(test_ui_bounce_result tests/test_bounce_result.cpp)
target_link_libraries(test_ui_bounce_result PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_bounce_result COMMAND test_ui_bounce_result)
set_tests_properties(ui_bounce_result PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Setup > About Sonora (ADR-0343): both versions, the restart notice, an
# engine without about.get read as unknown, the licence text.
add_executable(test_ui_about_window tests/test_about_window.cpp)
target_link_libraries(test_ui_about_window PRIVATE sonora_ui_qt sonora_version Qt6::Test)
target_compile_definitions(test_ui_about_window PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_about_window COMMAND test_ui_about_window)
set_tests_properties(ui_about_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Setup > About Sonora is never hidden: with and without the host's model,
# and the footer's version opens it.
add_executable(test_ui_about_always_visible tests/test_about_always_visible.cpp)
target_link_libraries(test_ui_about_always_visible PRIVATE sonora_ui_qt sonora_version Qt6::Test)
target_compile_definitions(test_ui_about_always_visible PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_about_always_visible COMMAND test_ui_about_always_visible)
set_tests_properties(ui_about_always_visible PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The shell opens, zooms and closes without one QML warning (binding loops,
# TypeErrors from windows reading a model that is not there).
add_executable(test_ui_qml_startup_silent tests/test_qml_startup_silent.cpp)
target_link_libraries(test_ui_qml_startup_silent PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_qml_startup_silent PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_qml_startup_silent COMMAND test_ui_qml_startup_silent)
set_tests_properties(ui_qml_startup_silent PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The update check's edge (ADR-0344): a loopback server captures the exact
# request (GET, fixed User-Agent and Accept-Language, no cookie, body or
# query), http refused off loopback, the size cap, an HTTP error.
add_executable(test_ui_update_fetch tests/test_update_fetch.cpp)
target_link_libraries(test_ui_update_fetch PRIVATE sonora_ui_update_core Qt6::Test)
add_test(NAME ui_update_fetch COMMAND test_ui_update_fetch)
set_tests_properties(ui_update_fetch PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The update model (ADR-0344): no traffic before the first-run answer or
# while Off, "Check now" as consent, the states, the gate, never installs.
add_executable(test_ui_update_model tests/test_update_model.cpp)
target_link_libraries(test_ui_update_model PRIVATE sonora_ui_update_core sonora_update_fakes Qt6::Test)
add_test(NAME ui_update_model COMMAND test_ui_update_model)
set_tests_properties(ui_update_model PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Setup > Preferences: the window, the file it keeps, a bad file refused.
add_executable(test_ui_preferences tests/test_preferences.cpp)
target_link_libraries(test_ui_preferences PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_preferences PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_preferences COMMAND test_ui_preferences)
set_tests_properties(ui_preferences PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(test_ui_preferences_engine_settings tests/test_preferences_engine_settings.cpp)
target_link_libraries(test_ui_preferences_engine_settings PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_preferences_engine_settings COMMAND test_ui_preferences_engine_settings)
set_tests_properties(ui_preferences_engine_settings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Preferences AutoMatch field (ADR-0233): range, send on change and hello.
# Preferences > Audio device (ADR-0248): the engine's list, Refresh, Apply,
# the no-device state and a held refusal.
add_executable(test_ui_audio_devices tests/test_audio_device_controls.cpp)
target_link_libraries(test_ui_audio_devices PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_audio_devices COMMAND test_ui_audio_devices)
set_tests_properties(ui_audio_devices PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Two or more audio interfaces (ADR-0289): the panel's model and the pickers'
# headings, the missing-interface dialog and the lost banner, and the strip's
# delay in frames and milliseconds.
add_executable(test_ui_interfaces tests/test_interfaces_model.cpp)
target_link_libraries(test_ui_interfaces PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_interfaces COMMAND test_ui_interfaces)
set_tests_properties(ui_interfaces PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(test_ui_interface_notices tests/test_interface_notices.cpp)
target_link_libraries(test_ui_interface_notices PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_interface_notices COMMAND test_ui_interface_notices)
set_tests_properties(ui_interface_notices PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(test_ui_strip_pdc tests/test_strip_pdc.cpp)
target_link_libraries(test_ui_strip_pdc PRIVATE sonora_ui_qt)
add_test(NAME ui_strip_pdc COMMAND test_ui_strip_pdc)

# The kiosk waits for the real engine and never runs on the fake; --demo and
# --fake-engine still do. Against sonora-engine itself where it is built.
add_executable(test_ui_engine_wait tests/test_engine_wait.cpp)
target_link_libraries(test_ui_engine_wait PRIVATE sonora_ui_qt sonora_client sonora_platform)
if(UNIX AND TARGET sonora-engine)
  target_compile_definitions(test_ui_engine_wait PRIVATE
    SONORA_ENGINE_BIN="$<TARGET_FILE:sonora-engine>")
  add_dependencies(test_ui_engine_wait sonora-engine)
endif()
add_test(NAME ui_engine_wait COMMAND test_ui_engine_wait)
set_tests_properties(ui_engine_wait PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The splash's stages and bar come from state, never from a clock.
add_executable(test_ui_loading_progress tests/test_loading_progress.cpp)
target_link_libraries(test_ui_loading_progress PRIVATE sonora_ui_qt)
add_test(NAME ui_loading_progress COMMAND test_ui_loading_progress)
add_executable(test_ui_startup_reveal tests/test_startup_reveal.cpp)
target_link_libraries(test_ui_startup_reveal PRIVATE sonora_ui_qt)
add_test(NAME ui_startup_reveal COMMAND test_ui_startup_reveal)
add_executable(test_ui_splash_window tests/test_splash_window.cpp)
target_link_libraries(test_ui_splash_window PRIVATE sonora_ui_qt)
add_test(NAME ui_splash_window COMMAND test_ui_splash_window)
set_tests_properties(ui_splash_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# --demo never writes to a live engine (a Load replaces its session). The
# engine and sonora-ui are run, not linked.
if(UNIX AND TARGET sonora-engine)
  add_executable(test_ui_demo_never_live tests/test_demo_never_live.cpp)
  target_link_libraries(test_ui_demo_never_live PRIVATE sonora_ui_core sonora_client sonora_platform)
  target_compile_definitions(test_ui_demo_never_live PRIVATE
    SONORA_UI_BIN="$<TARGET_FILE:sonora-ui>" SONORA_ENGINE_BIN="$<TARGET_FILE:sonora-engine>")
  add_dependencies(test_ui_demo_never_live sonora-ui sonora-engine)
  add_test(NAME ui_demo_never_live COMMAND test_ui_demo_never_live)
endif()

add_executable(test_ui_preferences_automatch tests/test_preferences_automatch.cpp)
target_link_libraries(test_ui_preferences_automatch PRIVATE sonora_ui_session Qt6::Test)
add_test(NAME ui_preferences_automatch COMMAND test_ui_preferences_automatch)
set_target_properties(test_ui_preferences_automatch PROPERTIES AUTOMOC ON)
# The record folder row and its chooser (ADR-0204 amendment of 2026-11-15).
add_executable(test_ui_preferences_record_folder tests/test_preferences_record_folder.cpp)
target_link_libraries(test_ui_preferences_record_folder PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_preferences_record_folder PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_preferences_record_folder COMMAND test_ui_preferences_record_folder)
set_tests_properties(ui_preferences_record_folder PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Click / Count Off at start (ADR-0075): the pure plan and the version-1 file.
add_executable(test_ui_transport_prefs tests/test_transport_prefs.cpp)
target_link_libraries(test_ui_transport_prefs PRIVATE sonora_ui_session Qt6::Test)
add_test(NAME ui_transport_prefs COMMAND test_ui_transport_prefs)
set_target_properties(test_ui_transport_prefs PROPERTIES AUTOMOC ON)

# Track > Freeze, Commit, Unfreeze, Process Selection (ADR-0051): the menu over
# FakeEngine's wire, the argument it sends, progress and the held notice.
add_executable(test_ui_render_in_place tests/test_render_in_place.cpp)
target_link_libraries(test_ui_render_in_place PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_render_in_place PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_render_in_place COMMAND test_ui_render_in_place)
set_tests_properties(ui_render_in_place PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Counters, ruler, grid and snap through the whole tempo map; the Transport
# window's model on a scripted transport; then the window in the real QML,
# opened by Pro Tools' key and by its button.
add_executable(test_ui_transport tests/test_transport.cpp)
target_link_libraries(test_ui_transport PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_transport PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_transport COMMAND test_ui_transport)
set_tests_properties(ui_transport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# ADR-0129: the three record-mode switches in the Transport bar and window on
# a fake engine: each sends its command, lit from the replica; a refusal
# during a take is held; the Pro Tools chords resolve to the same commands.
add_executable(test_ui_transport_modes tests/test_transport_modes.cpp)
target_link_libraries(test_ui_transport_modes PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_transport_modes PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_transport_modes COMMAND test_ui_transport_modes)
set_tests_properties(ui_transport_modes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Record Safe (ADR-0245) in the real QML over a recording adapter: Ctrl-click
# on R toggles the flag and the padlock follows the replica; a refused arm is
# held.
add_executable(test_ui_record_safe tests/test_record_safe.cpp)
target_link_libraries(test_ui_record_safe PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_record_safe PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_record_safe COMMAND test_ui_record_safe)
set_tests_properties(ui_record_safe PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Edit window's document as the engine's, on FakeEngine (ADR-0007 M7).
add_executable(test_ui_replica_document tests/test_replica_document.cpp)
target_link_libraries(test_ui_replica_document PRIVATE sonora_ui_edit)
add_test(NAME ui_replica_document COMMAND test_ui_replica_document)

# The same document on sonora-engine as a process, across lost connections.
# The engine is run, not linked (ADR-0007 §1).
if(UNIX AND TARGET sonora-engine)
  add_executable(test_ui_replica_reconnect tests/test_replica_reconnect.cpp)
  target_link_libraries(test_ui_replica_reconnect PRIVATE sonora_ui_core sonora_client sonora_platform)
  target_compile_definitions(test_ui_replica_reconnect PRIVATE
    SONORA_ENGINE_BIN="$<TARGET_FILE:sonora-engine>")
  add_dependencies(test_ui_replica_reconnect sonora-engine)
  add_test(NAME ui_replica_reconnect COMMAND test_ui_replica_reconnect)
endif()

# Insert slots (ADR-0012 checklist 6) on FakeEngine: add, move, copy,
# bypass, remove, faults, parameters, undo, and File > Save flushing the
# plugins' state before it writes; then the Mix window's slots, chooser and
# panel loaded on the offscreen platform.
add_executable(test_ui_inserts tests/test_inserts.cpp)
target_link_libraries(test_ui_inserts PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_inserts COMMAND test_ui_inserts)
set_tests_properties(ui_inserts PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The chooser's group table and width rule, and that every native bundle's
# declared class lands in a named group, not Other (ADR-0249).
add_executable(test_ui_plugin_groups tests/test_plugin_groups.cpp)
target_link_libraries(test_ui_plugin_groups PRIVATE sonora_ui_inserts)
target_compile_definitions(test_ui_plugin_groups PRIVATE
  SONORA_NATIVE_PLUGINS_DIR="${PROJECT_SOURCE_DIR}/plugins/native")
add_test(NAME ui_plugin_groups COMMAND test_ui_plugin_groups)
# Inserts on the aux returns and the Master, the returns' meters (ADR-0244).
# ADR-0367: a mono strip a widening insert makes stereo, and back.
add_executable(test_ui_widened_strip tests/test_widened_strip.cpp)
target_link_libraries(test_ui_widened_strip PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_widened_strip COMMAND test_ui_widened_strip)
set_tests_properties(ui_widened_strip PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The strip filters (ADR-0371): the model to the engine, the commands, and
# StripFilters.qml's switch, knob and narrow popover.
add_executable(test_ui_strip_filters tests/test_strip_filters.cpp)
target_link_libraries(test_ui_strip_filters PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_strip_filters COMMAND test_ui_strip_filters)
set_tests_properties(ui_strip_filters PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(test_ui_aux_inserts tests/test_aux_inserts.cpp)
target_link_libraries(test_ui_aux_inserts PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_aux_inserts COMMAND test_ui_aux_inserts)
set_tests_properties(ui_aux_inserts PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The side-chain key chooser's logic (ADR-0058): offered only to a plugin with
# a key input, None plus every bus, one undo step, a loop refused, a stale bus.
add_executable(test_ui_insert_key tests/test_insert_key.cpp)
target_link_libraries(test_ui_insert_key PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_insert_key COMMAND test_ui_insert_key)

# The slot.* keys (insert cursor, browse, bypass, remove, editor, reorder, A/B)
# and the key maps that bind them.
add_executable(test_ui_insert_shortcuts tests/test_insert_shortcuts.cpp)
target_link_libraries(test_ui_insert_shortcuts PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_insert_shortcuts COMMAND test_ui_insert_shortcuts)
set_tests_properties(ui_insert_shortcuts PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# A value typed into a parameter's readout, the hint's range and default, and
# Escape closing the insert panel through the window's key filter.
add_executable(test_ui_insert_param_text tests/test_insert_param_text.cpp)
target_link_libraries(test_ui_insert_param_text PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_insert_param_text COMMAND test_ui_insert_param_text)
set_tests_properties(ui_insert_param_text PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# A new AS Tuner insert starts at the session key (ADR-0294).
add_executable(test_ui_insert_tuner_seed tests/test_insert_tuner_seed.cpp)
target_link_libraries(test_ui_insert_tuner_seed PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_insert_tuner_seed COMMAND test_ui_insert_tuner_seed)
# ADR-0390: what a new de-esser and tube EQ open with, by LV2 and VST3 catalog entries.
add_executable(test_ui_insert_start_values tests/test_insert_start_values.cpp)
target_link_libraries(test_ui_insert_start_values PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_insert_start_values COMMAND test_ui_insert_start_values)
add_executable(test_ui_new_insert_params tests/test_new_insert_params.cpp)
target_link_libraries(test_ui_new_insert_params PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_new_insert_params COMMAND test_ui_new_insert_params)

# A new AS Reverb, AS Echo or AS Chorus starts on the newer algorithm.
add_executable(test_ui_insert_fresh_params tests/test_insert_fresh_params.cpp)
target_link_libraries(test_ui_insert_fresh_params PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_insert_fresh_params COMMAND test_ui_insert_fresh_params)

# A plug-in's own editor from the insert panel (ADR-0088) on FakeEngine: open,
# raise, a failure's held banner with the generic controls offered, a host
# that stopped, a closed editor, a new connection's replay; then the panel's
# Editor button and banner loaded offscreen.
add_executable(test_ui_insert_editor tests/test_insert_editor.cpp)
target_link_libraries(test_ui_insert_editor PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_insert_editor COMMAND test_ui_insert_editor)
set_tests_properties(ui_insert_editor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The insert panel's response graphs (ADR-0272) on FakeEngine: the bands an EQ's
# parameters make, a node drag as one undo step, the threshold handle, the
# watch lifecycle of the spectrum, the history, and the views offscreen.
add_executable(test_ui_response_graphs tests/test_response_graphs.cpp)
target_link_libraries(test_ui_response_graphs PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_response_graphs COMMAND test_ui_response_graphs)
set_tests_properties(ui_response_graphs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# How far a dynamic EQ band has moved: on the graph and in its controls' heading.
add_executable(test_ui_response_graph_dynamics tests/test_response_graph_dynamics.cpp)
target_link_libraries(test_ui_response_graph_dynamics PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_response_graph_dynamics COMMAND test_ui_response_graph_dynamics)
set_tests_properties(ui_response_graph_dynamics PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The insert panel's graphs: none drawn without data, controls first when the
# plug-in is not running, every graph named with its axes.
add_executable(test_ui_plugin_panel_meters tests/test_plugin_panel_meters.cpp)
target_link_libraries(test_ui_plugin_panel_meters PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_plugin_panel_meters COMMAND test_ui_plugin_panel_meters)
set_tests_properties(ui_plugin_panel_meters PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The generic Insert panel's layout (ADR-0304): no overlap, no clipped label,
# cells as tall as their content, drop-downs above six choices, a remembered
# width and folded sections, on catalogs shaped like the native plug-ins.
add_executable(test_ui_insert_panel_layout tests/test_insert_panel_layout.cpp)
target_link_libraries(test_ui_insert_panel_layout PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_insert_panel_layout COMMAND test_ui_insert_panel_layout)
set_tests_properties(ui_insert_panel_layout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The banded (multiband) panel, ADR-0308: the words and limits of the crossover
# strip without a window, then the view model and the QML against FakeEngine's
# banded plug-in.
# What the interface says about its own controls, one test per area: the
# hardware-style faceplates, the generic insert panel, a Mix strip, the track
# heights of the Edit window, and the tooltip every one of them uses.
foreach(_t faceplates drum_trigger_face faceplate_deesser_tube_eq faceplate_console_eq faceplate_channel faceplate_cabs faceplate_rig faceplate_controls face_values stereo_lock_meter stereo_lock_panel mastering2_panel plugin_help insert_presets insert_panel_clarity mix_strip_clarity edit_track_heights tip theme_names
           track_header_geometry mix_hidden_follows mix_strips_filter dialog_fit)
  add_executable(test_ui_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_ui_${_t} PRIVATE src tests)
  target_link_libraries(test_ui_${_t} PRIVATE sonora_ui_qt Qt6::Test)
  add_test(NAME ui_${_t} COMMAND test_ui_${_t})
  set_tests_properties(ui_${_t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
target_link_libraries(test_ui_mix_hidden_follows PRIVATE sonora_session_files)
# The composition root (main.cpp and what it was split into): the whole
# process on the fake engine with the demo session, one frame saved, exit 0.
add_test(NAME ui_app_smoke COMMAND sonora-ui --demo --fake-engine --capture-size 640x360
         --screenshot ${CMAKE_CURRENT_BINARY_DIR}/ui_app_smoke.png --after 1)
set_tests_properties(ui_app_smoke PROPERTIES TIMEOUT 120 ENVIRONMENT
  "QT_QPA_PLATFORM=offscreen;HOME=${CMAKE_CURRENT_BINARY_DIR}/ui_app_smoke_home;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/ui_app_smoke_home")
target_sources(test_ui_faceplates PRIVATE tests/faceplates_tables.cpp tests/faceplates_panel.cpp tests/faceplates_dynamics.cpp
               tests/faceplates_units.cpp tests/faceplates_gates.cpp tests/faceplates_heads.cpp
               tests/faceplates_trim_modes.cpp)
# The heads' circuits themselves (ADR-0417), with the amp suite's walk of their
# switch positions; plugins/native is configured before ui/qt.
target_link_libraries(test_ui_faceplates PRIVATE sonora_native_amp_suite)
# Its table of controls is checked against the processors' own parameter ids.
target_compile_definitions(test_ui_faceplates PRIVATE SONORA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_compile_definitions(test_ui_faceplate_deesser_tube_eq PRIVATE SONORA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
# Its help files are checked against the same parameter sources, and against the brand list.
target_compile_definitions(test_ui_plugin_help PRIVATE SONORA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
# Its rows are checked against every presets.json in the tree.
target_compile_definitions(test_ui_insert_presets PRIVATE SONORA_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_compile_definitions(test_ui_theme_names PRIVATE SONORA_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
# A two or three channel head marks the knobs of the channels not playing, and
# a touch selects theirs; which those are is asked of the circuits.
add_executable(test_ui_faceplate_head_channels tests/test_faceplate_head_channels.cpp)
target_include_directories(test_ui_faceplate_head_channels PRIVATE src tests)
target_link_libraries(test_ui_faceplate_head_channels PRIVATE sonora_ui_qt sonora_native_amp_suite Qt6::Test)
add_test(NAME ui_faceplate_head_channels COMMAND test_ui_faceplate_head_channels)
set_tests_properties(ui_faceplate_head_channels PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(test_ui_band_text tests/test_band_text.cpp)
target_link_libraries(test_ui_band_text PRIVATE sonora_ui_qt)
add_test(NAME ui_band_text COMMAND test_ui_band_text)
# The trim faceplate (ADR-0345): words and saturation memory, the view from a
# fake telemetry, and the target file's visibility and refusals.
foreach(_t trim_text trim_view trim_files)
  add_executable(test_ui_${_t} tests/test_${_t}.cpp)
  target_link_libraries(test_ui_${_t} PRIVATE sonora_ui_qt)
  add_test(NAME ui_${_t} COMMAND test_ui_${_t})
endforeach()
add_executable(test_ui_multiband_panel tests/test_multiband_panel.cpp)
target_link_libraries(test_ui_multiband_panel PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_multiband_panel COMMAND test_ui_multiband_panel)
set_tests_properties(ui_multiband_panel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(test_ui_multiband_scene tests/test_multiband_scene.cpp)
target_link_libraries(test_ui_multiband_scene PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_multiband_scene COMMAND test_ui_multiband_scene)
set_tests_properties(ui_multiband_scene PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Slice D of the same graphs: harmonics, LFO shape and echoes.
add_executable(test_ui_response_graph_shapes tests/test_response_graph_shapes.cpp)
target_link_libraries(test_ui_response_graph_shapes PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_response_graph_shapes COMMAND test_ui_response_graph_shapes)
set_tests_properties(ui_response_graph_shapes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The plug-in manager (ADR-0065) on FakeEngine: the catalog's three kinds of
# entry, the filters, block and unblock round-tripping through the engine's
# next catalog, rescan, favourites kept through a fake store (and refused
# when it cannot save), then the chooser's Manage, star and Favourites
# loaded offscreen.
add_executable(test_ui_loop_browser tests/test_loop_browser.cpp)
target_link_libraries(test_ui_loop_browser PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_loop_browser COMMAND test_ui_loop_browser)
set_tests_properties(ui_loop_browser PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The real adapters behind the browser: folder scan, engine audition, import.
add_executable(test_ui_loop_adapters tests/test_loop_adapters.cpp)
target_link_libraries(test_ui_loop_adapters PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_loop_adapters COMMAND test_ui_loop_adapters)
set_tests_properties(ui_loop_adapters PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(test_ui_plugin_manager tests/test_plugin_manager.cpp)
target_link_libraries(test_ui_plugin_manager PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_plugin_manager COMMAND test_ui_plugin_manager)
set_tests_properties(ui_plugin_manager PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Example and test plug-ins are never offered, and still resolve by id.
add_executable(test_ui_plugin_offer tests/test_plugin_offer.cpp)
target_link_libraries(test_ui_plugin_offer PRIVATE sonora_ui_qt)
add_test(NAME ui_plugin_offer COMMAND test_ui_plugin_offer)
set_tests_properties(ui_plugin_offer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Sends and aux buses (ADR-0022) on FakeEngine: assign, reassign, a new bus
# with its send, the send window's values, a loop offered with its reason
# and refused, undo of structure and not of values; then the Mix window's
# send slots, aux strips, chooser and send window loaded offscreen.
add_executable(test_ui_sends tests/test_sends.cpp)
target_link_libraries(test_ui_sends PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_sends COMMAND test_ui_sends)
set_tests_properties(ui_sends PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Out chooser lists the device's own outputs by its names, routes a track
# or an aux bus to one (RouteToHardware), shows a route the device lacks as
# missing, and carries the same list into the New Tracks dialog (ADR-0273).
add_executable(test_ui_hw_outputs tests/test_hw_outputs.cpp)
target_link_libraries(test_ui_hw_outputs PRIVATE sonora_ui_qt)
add_test(NAME ui_hw_outputs COMMAND test_ui_hw_outputs)
set_tests_properties(ui_hw_outputs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# File > Open on FakeEngine (#109 review): a refused Open gives the window
# back to the session it had, and both Open refusals are held notices.
add_executable(test_ui_session_open tests/test_session_open.cpp)
target_link_libraries(test_ui_session_open PRIVATE sonora_ui_session sonora_session_files)
add_test(NAME ui_session_open COMMAND test_ui_session_open)
set_tests_properties(ui_session_open PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Opening Sonora restores the last session as of its autosave (ADR-0303).
add_executable(test_ui_session_restore tests/test_session_restore.cpp)
target_link_libraries(test_ui_session_restore PRIVATE sonora_ui_session sonora_session_files Qt6::Test)
add_test(NAME ui_session_restore COMMAND test_ui_session_restore)
set_tests_properties(ui_session_restore PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# An untitled session's autosave: listed, recovered, offered once at launch.
add_executable(test_ui_unsaved_offer tests/test_unsaved_offer.cpp)
target_link_libraries(test_ui_unsaved_offer PRIVATE sonora_ui_session sonora_session_files)
add_test(NAME ui_unsaved_offer COMMAND test_ui_unsaved_offer)
set_tests_properties(ui_unsaved_offer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# A second launch hands its session to the window that is open.
add_executable(test_ui_instance_link tests/test_instance_link.cpp)
target_link_libraries(test_ui_instance_link PRIVATE sonora_ui_instance sonora_session_files)
add_test(NAME ui_instance_link COMMAND test_ui_instance_link)
set_tests_properties(ui_instance_link PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(test_ui_autosave_stamp tests/test_autosave_stamp.cpp)
target_link_libraries(test_ui_autosave_stamp PRIVATE sonora_ui_session Qt6::Test)
add_test(NAME ui_autosave_stamp COMMAND test_ui_autosave_stamp)
set_tests_properties(ui_autosave_stamp PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(test_ui_open_dashboard tests/test_open_dashboard.cpp)
target_link_libraries(test_ui_open_dashboard PRIVATE sonora_ui_session sonora_session_files)
add_test(NAME ui_open_dashboard COMMAND test_ui_open_dashboard)
set_tests_properties(ui_open_dashboard PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Setup > I/O Setup (the ports' names, a track's input picked by them, the
# output paths of ADR-0060, the refusals held) and File > New Session on
# FakeEngine (written only once the engine has its Load).
add_executable(test_ui_io_setup tests/test_io_setup.cpp)
target_link_libraries(test_ui_io_setup PRIVATE sonora_ui_qt)
add_test(NAME ui_io_setup COMMAND test_ui_io_setup)
set_tests_properties(ui_io_setup PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# A known interface's channels by its panel's labels ("ADAT 1", not "In 11"),
# a rename winning, and the numbers for any other device.
add_executable(test_ui_device_channel_names tests/test_device_channel_names.cpp)
target_link_libraries(test_ui_device_channel_names PRIVATE sonora_ui_session)
add_test(NAME ui_device_channel_names COMMAND test_ui_device_channel_names)
set_tests_properties(ui_device_channel_names PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The input picked on the Edit header and the Mix strip (TrackInputButton,
# InputPicker) over one IoSetupModel, loaded offscreen.
add_executable(test_ui_track_input_selector tests/test_track_input_selector.cpp)
target_link_libraries(test_ui_track_input_selector PRIVATE sonora_ui_qt)
add_test(NAME ui_track_input_selector COMMAND test_ui_track_input_selector)
set_tests_properties(ui_track_input_selector PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Session templates (ADR-0030): Save as Template and New from Template in
# the window, behind common/session_files and on FakeEngine.
add_executable(test_ui_session_templates tests/test_session_templates.cpp)
target_link_libraries(test_ui_session_templates PRIVATE sonora_ui_session sonora_session_files sonora_sha256)
add_test(NAME ui_session_templates COMMAND test_ui_session_templates)
set_tests_properties(ui_session_templates PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# A session at another sample rate (ADR-0270): the engine is switched, then
# the Open or New runs; a refusal is held; no switch refuses as before.
add_executable(test_ui_session_rate_switch tests/test_session_rate_switch.cpp)
target_link_libraries(test_ui_session_rate_switch PRIVATE sonora_ui_session)
add_test(NAME ui_session_rate_switch COMMAND test_ui_session_rate_switch)
set_tests_properties(ui_session_rate_switch PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The track limit main() wires is the engine's capacity, not its inputs
# (ADR-0271): an 8-input engine of 128 tracks takes a ninth.
add_executable(test_ui_engine_track_capacity tests/test_engine_track_capacity.cpp)
target_link_libraries(test_ui_engine_track_capacity PRIVATE sonora_ui_session)
add_test(NAME ui_engine_track_capacity COMMAND test_ui_engine_track_capacity)
set_tests_properties(ui_engine_track_capacity PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Save as Template into a category (ADR-0146 §4), on the same rig.
add_executable(test_ui_session_template_categories tests/test_session_template_save_category.cpp)
target_link_libraries(test_ui_session_template_categories PRIVATE sonora_ui_session sonora_session_files)
add_test(NAME ui_session_template_categories COMMAND test_ui_session_template_categories)
set_tests_properties(ui_session_template_categories PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# One meter notation (ADR-0298): scale, level feed, M / L R labels, the plug-in panel.
add_executable(test_ui_meter_notation tests/test_meter_notation.cpp)
target_link_libraries(test_ui_meter_notation PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_meter_notation COMMAND test_ui_meter_notation)
set_tests_properties(ui_meter_notation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Strip metering: post-fader peaks, the Pre/Post point, the over latch, one
# read per tick, on a recording adapter.
add_executable(test_ui_strip_metering tests/test_strip_metering.cpp)
target_link_libraries(test_ui_strip_metering PRIVATE sonora_ui_qt)
add_test(NAME ui_strip_metering COMMAND test_ui_strip_metering)
set_tests_properties(ui_strip_metering PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# ADR-0365: a meter at rest requests no frame.
add_executable(test_ui_meter_repaint tests/test_meter_repaint.cpp)
target_link_libraries(test_ui_meter_repaint PRIVATE sonora_ui_qt)
add_test(NAME ui_meter_repaint COMMAND test_ui_meter_repaint)
set_tests_properties(ui_meter_repaint PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Mix window on the monitor bus, on FakeEngine: typed gain and pan,
# strips by display order, fader rides (ParameterChange per step, one SetMix
# at release), Alt- and Ctrl-clicks on solo and mute; then the QML.
add_executable(test_ui_mix tests/test_mix.cpp)
target_link_libraries(test_ui_mix PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix COMMAND test_ui_mix)
set_tests_properties(ui_mix PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The varispeed field: percent text, the range refusals, the ratio sent.
add_executable(test_ui_transport_varispeed tests/test_transport_varispeed.cpp)
target_link_libraries(test_ui_transport_varispeed PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_transport_varispeed COMMAND test_ui_transport_varispeed)
set_tests_properties(ui_transport_varispeed PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The master's loudness: the readings as the engine publishes them, the
# target presets, the reset and its refusals, the panel in QML.
add_executable(test_ui_loudness tests/test_loudness.cpp)
target_link_libraries(test_ui_loudness PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_loudness COMMAND test_ui_loudness)
set_tests_properties(ui_loudness PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Step Sequencer window: the pattern edits, mute/solo, the clamps and
# the QML grid and lane.
add_executable(test_step_sequencer tests/test_step_sequencer.cpp)
target_link_libraries(test_step_sequencer PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_step_sequencer COMMAND test_step_sequencer)
set_tests_properties(ui_step_sequencer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Key maps on the control API: commands routed by domain, the Commands
# Keyboard Focus toggle, the profile switch and what it remembers, on
# FakeEngine; then the Keys menu and the a-z button in the real QML.
add_executable(test_ui_keymaps tests/test_keymaps.cpp)
target_link_libraries(test_ui_keymaps PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_keymaps PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_keymaps COMMAND test_ui_keymaps)
set_tests_properties(ui_keymaps PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Key sequences (ADR-0295) through the real router with a fake handler.
add_executable(test_ui_key_router_sequences tests/test_key_router_sequences.cpp)
target_link_libraries(test_ui_key_router_sequences PRIVATE sonora_ui_qt)
add_test(NAME ui_key_router_sequences COMMAND test_ui_key_router_sequences)

# The status text of an open key sequence outlives the usual hold.
add_executable(test_ui_shell_pending_sequence tests/test_shell_pending_sequence.cpp)
target_link_libraries(test_ui_shell_pending_sequence PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_shell_pending_sequence COMMAND test_ui_shell_pending_sequence)
set_tests_properties(ui_shell_pending_sequence PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Play of the Edit selection: its range sent with transport.play only to an
# engine whose Hello announces it, on FakeEngine and across a reconnect.
add_executable(test_ui_play_range tests/test_play_range.cpp)
target_link_libraries(test_ui_play_range PRIVATE sonora_ui_shell Qt6::Test)
target_compile_definitions(test_ui_play_range PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_play_range COMMAND test_ui_play_range)
set_tests_properties(ui_play_range PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Groups polish: dialog swatches inside, the list by command at a narrow window,
# a header with and without group chips.
add_executable(test_ui_groups_polish tests/test_groups_polish.cpp)
target_link_libraries(test_ui_groups_polish PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_groups_polish PRIVATE
  SONORA_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts"
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_groups_polish COMMAND test_ui_groups_polish)
set_tests_properties(ui_groups_polish PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The VU dial's numbers, measured at every size a faceplate gives the meter.
add_executable(test_ui_face_vu_geometry tests/test_face_vu_geometry.cpp)
target_include_directories(test_ui_face_vu_geometry PRIVATE src tests)
target_link_libraries(test_ui_face_vu_geometry PRIVATE sonora_ui_qt)
target_compile_definitions(test_ui_face_vu_geometry PRIVATE
  SONORA_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts")
add_test(NAME ui_face_vu_geometry COMMAND test_ui_face_vu_geometry)
set_tests_properties(ui_face_vu_geometry PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The tooltip words answer for every unit, and per unit where two share a key.
add_executable(test_ui_face_help tests/test_face_help.cpp)
target_include_directories(test_ui_face_help PRIVATE src)
target_link_libraries(test_ui_face_help PRIVATE sonora_ui_qt)
add_test(NAME ui_face_help COMMAND test_ui_face_help)
set_tests_properties(ui_face_help PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Mix and Edit share track visibility, the Groups list is in Mix too, the group
# colour is on the name plate, and loading Mix prints no "Unable to assign".
add_executable(test_ui_mix_edit_sync tests/test_mix_edit_sync.cpp)
target_include_directories(test_ui_mix_edit_sync PRIVATE src)
target_link_libraries(test_ui_mix_edit_sync PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix_edit_sync COMMAND test_ui_mix_edit_sync)
set_tests_properties(ui_mix_edit_sync PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The closed Groups list keeps its opener in a rail of its own.
add_executable(test_ui_groups_list_rail tests/test_groups_list_rail.cpp)
target_link_libraries(test_ui_groups_list_rail PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_groups_list_rail PRIVATE
  SONORA_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts"
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_groups_list_rail COMMAND test_ui_groups_list_rail)
set_tests_properties(ui_groups_list_rail PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The top bar's dropout triangle: a real hover says what it counts.
add_executable(test_ui_dropout_badge tests/test_dropout_badge.cpp)
target_link_libraries(test_ui_dropout_badge PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_dropout_badge PRIVATE
  SONORA_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts"
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_dropout_badge COMMAND test_ui_dropout_badge)
set_tests_properties(ui_dropout_badge PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# ADR-0250: the compact toolbar over both windows.
add_executable(test_ui_compact_toolbar tests/test_compact_toolbar.cpp)
target_link_libraries(test_ui_compact_toolbar PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_compact_toolbar PRIVATE
  SONORA_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts"
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_compact_toolbar COMMAND test_ui_compact_toolbar)
set_tests_properties(ui_compact_toolbar PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME ui_compact_toolbar_125 COMMAND test_ui_compact_toolbar)
set_tests_properties(ui_compact_toolbar_125 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1.25")
add_test(NAME ui_compact_toolbar_150 COMMAND test_ui_compact_toolbar)
set_tests_properties(ui_compact_toolbar_150 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1.5")
add_test(NAME ui_compact_toolbar_200 COMMAND test_ui_compact_toolbar)
set_tests_properties(ui_compact_toolbar_200 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=2")
add_test(NAME ui_compact_toolbar_bigfont COMMAND test_ui_compact_toolbar)
set_tests_properties(ui_compact_toolbar_bigfont PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;SONORA_TEST_BIG_FONT=1")

add_executable(test_ui_shell tests/test_shell.cpp)
target_link_libraries(test_ui_shell PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_shell PRIVATE
  SONORA_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts"
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_shell COMMAND test_ui_shell)
set_tests_properties(ui_shell PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# test_render renders frames, so it needs a display and OpenGL: Xvfb and
# llvmpipe, on xcb. The offscreen platform would give the software scene
# graph, where meters draw nothing by design.
add_executable(test_ui_render tests/test_render.cpp)
target_link_libraries(test_ui_render PRIVATE sonora_ui_session Qt6::Test)
# A private Xvfb per run, through tests/with-xvfb.sh, which says why it is
# not xvfb-run.
find_program(SONORA_XVFB Xvfb)
if(SONORA_XVFB)
  add_test(NAME ui_render
           COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/with-xvfb.sh 1280x720x24
                   $<TARGET_FILE:test_ui_render>)
  set_tests_properties(ui_render PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=xcb"
                       FAIL_REGULAR_EXPRESSION "Binding loop")
else()
  message(STATUS "ui/qt: Xvfb not found; ui_render (a rendered frame) is not run")
endif()

# The Mix window's layout at 1920x1080, 18 and 48 tracks: fixed strip
# widths, the master pinned, the fader zone's share of the strip height.
add_executable(test_ui_mix_layout tests/test_mix_layout.cpp)
target_link_libraries(test_ui_mix_layout PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix_layout COMMAND test_ui_mix_layout)
set_tests_properties(ui_mix_layout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# Scrolling the Mix window: wheel, Shift+wheel, touchpad, the draggable bar,
# the Master pinned, and up and down in a short window.
add_executable(test_ui_track_click tests/test_track_click.cpp)
target_link_libraries(test_ui_track_click PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_track_click COMMAND test_ui_track_click)
set_tests_properties(ui_track_click PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# A held pan or fader (ui.mix_move_latency A): Touch/Move/Release only, one
# SetMix at release, Escape, the wheel burst; then what a held move costs.
add_executable(test_ui_mix_hold tests/test_mix_hold.cpp)
target_link_libraries(test_ui_mix_hold PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix_hold COMMAND test_ui_mix_hold)
set_tests_properties(ui_mix_hold PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# A fader whose volume lane plays: it follows the lane, a hand in Read is
# refused with the way out, and Read is lit apart from Off, in Mix and Edit.
add_executable(test_ui_mix_lane_fader tests/test_mix_lane_fader.cpp)
target_link_libraries(test_ui_mix_lane_fader PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix_lane_fader COMMAND test_ui_mix_lane_fader)
set_tests_properties(ui_mix_lane_fader PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The bus faders and their meters under a real mouse (plan mixer.bus_fader_vu
# A2): the aux strip's and the Master's reach the engine, the meters follow
# the published peaks, nothing is drawn over the fader's hit area.
add_executable(test_ui_mix_bus_fader tests/test_mix_bus_fader.cpp)
target_link_libraries(test_ui_mix_bus_fader PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix_bus_fader COMMAND test_ui_mix_bus_fader)
set_tests_properties(ui_mix_bus_fader PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")
# The aux returns' solo, mute, pan, wheel and Touch automation, and the held
# peaks, over the fake engine.
add_executable(test_ui_console_strips tests/test_console_strips.cpp)
target_link_libraries(test_ui_console_strips PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_console_strips COMMAND test_ui_console_strips)
set_tests_properties(ui_console_strips PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(measure_mix_move_ui tests/measure_mix_move_ui.cpp)
target_link_libraries(measure_mix_move_ui PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix_move_cost COMMAND measure_mix_move_ui)
set_tests_properties(ui_mix_move_cost PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     RUN_SERIAL TRUE FAIL_REGULAR_EXPRESSION "Binding loop")

add_executable(test_ui_edit_hscroll tests/test_edit_hscroll.cpp)
target_link_libraries(test_ui_edit_hscroll PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_edit_hscroll COMMAND test_ui_edit_hscroll)
set_tests_properties(ui_edit_hscroll PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

add_executable(test_ui_mix_pan tests/test_mix_pan.cpp)
target_link_libraries(test_ui_mix_pan PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix_pan COMMAND test_ui_mix_pan)
set_tests_properties(ui_mix_pan PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

add_executable(test_ui_mix_scroll tests/test_mix_scroll.cpp)
target_link_libraries(test_ui_mix_scroll PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix_scroll COMMAND test_ui_mix_scroll)
set_tests_properties(ui_mix_scroll PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# The wheel with a window open: no fader, pan or timeline moves under it.
add_executable(test_ui_overlay_wheel tests/test_overlay_wheel.cpp)
target_link_libraries(test_ui_overlay_wheel PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_overlay_wheel COMMAND test_ui_overlay_wheel)
set_tests_properties(ui_overlay_wheel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# Comping (ADR-0031, ADR-0049): take lanes under a track, a range dragged
# across a lane and copied to the main playlist, Quick Swipe, a new comp,
# Consolidate's request and its held notices; then the exit test, a Pro Tools
# engineer comping a vocal in the real window (ui.comping.exit_test).
add_executable(test_ui_comping tests/test_comping.cpp)
target_link_libraries(test_ui_comping PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_comping PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_comping COMMAND test_ui_comping)
set_tests_properties(ui_comping PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The comping exit test as a machine can run it (ui.comping.exit_test): the
# checklist's scenario in the real window, by the Pro Tools keys, on a
# recording adapter. The listening and the human run stay open.
add_executable(test_ui_comping_exit tests/test_comping_exit_scenario.cpp)
target_link_libraries(test_ui_comping_exit PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_comping_exit PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_comping_exit COMMAND test_ui_comping_exit)
set_tests_properties(ui_comping_exit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Make Main on a take lane header (ADR-0049, update of 2026-11-18); a file of
# its own, apart from the exit test.
add_executable(test_ui_comping_make_main tests/test_comping_make_main.cpp)
target_link_libraries(test_ui_comping_make_main PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_comping_make_main PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_comping_make_main COMMAND test_ui_comping_make_main)
set_tests_properties(ui_comping_make_main PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Track menu on a selection (plan ui.track_context_menu): the menu itself,
# and the commands it sends; a header and a rig of their own.
foreach(_t track_menu_multi track_selection_commands track_selection_controls)
  add_executable(test_ui_${_t} tests/test_${_t}.cpp)
  target_link_libraries(test_ui_${_t} PRIVATE sonora_ui_qt Qt6::Test)
  add_test(NAME ui_${_t} COMMAND test_ui_${_t})
  set_tests_properties(ui_${_t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# Import Audio (ui.editing.import): the copy at the session rate, the one-step
# placement, the refusals, the browser, on FakeEngine.
add_executable(test_ui_import tests/test_import.cpp)
target_link_libraries(test_ui_import PRIVATE sonora_ui_session)
add_test(NAME ui_import COMMAND test_ui_import)
set_tests_properties(ui_import PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Import Session Data (ADR-0123 item 6): the panel's model with fakes.
add_executable(test_ui_import_foreign tests/test_import_foreign.cpp)
target_link_libraries(test_ui_import_foreign PRIVATE sonora_ui_session)
target_compile_definitions(test_ui_import_foreign PRIVATE
  SONORA_AAF_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/interchange/tests/fixtures/aaf"
  SONORA_PTX_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/interchange/ptx/tests/fixtures")
add_test(NAME ui_import_foreign COMMAND test_ui_import_foreign)
set_tests_properties(ui_import_foreign PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  SKIP_RETURN_CODE 77)

add_executable(test_ui_session_import tests/test_session_import_ui.cpp)
target_link_libraries(test_ui_session_import PRIVATE sonora_ui_session sonora_session_files)
add_test(NAME ui_session_import COMMAND test_ui_session_import)
set_tests_properties(ui_session_import PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Knob.qml from the keyboard (native.editors.knob): one begin/moved/end per
# press, step sizes, Home resets, Slider role and value text.
add_executable(test_ui_knob_keys tests/test_knob_keys.cpp)
target_link_libraries(test_ui_knob_keys PRIVATE sonora_ui_qt Qt6::Test)
set_target_properties(test_ui_knob_keys PROPERTIES AUTOMOC ON)
add_test(NAME ui_knob_keys COMMAND test_ui_knob_keys)
set_tests_properties(ui_knob_keys PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_executable(test_ui_insert_controls tests/test_insert_controls.cpp)
target_link_libraries(test_ui_insert_controls PRIVATE sonora_ui_qt Qt6::Test)
set_target_properties(test_ui_insert_controls PROPERTIES AUTOMOC ON)
add_test(NAME ui_insert_controls COMMAND test_ui_insert_controls)
set_tests_properties(ui_insert_controls PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Split into stems (ADR-0223): the controller on a fake importer, the real
# importer on a ModelDocument. Cancel or failure adds no tracks.
add_executable(test_ui_stem_split_controller tests/test_stem_split_controller.cpp)
target_link_libraries(test_ui_stem_split_controller PRIVATE sonora_ui_stemsplit Qt6::Test)
add_test(NAME ui_stem_split_controller COMMAND test_ui_stem_split_controller)
set_tests_properties(ui_stem_split_controller PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Sync window (ADR-0124 amendment of 2026-11-15).
include(ltc_sync.cmake)

# Note Pitch panel entry (ADR-0143): enabled, disabled and hidden by the
# engine's Hello read and the selection; the panel opens on the model.
if(TARGET sonora_ui_pitchentry)
  add_executable(test_ui_pitch_panel_entry tests/test_pitch_panel_entry.cpp)
  target_link_libraries(test_ui_pitch_panel_entry PRIVATE sonora_ui_pitchentry sonora_ui_qt Qt6::Test)
  add_test(NAME ui_pitch_panel_entry COMMAND test_ui_pitch_panel_entry)
  set_tests_properties(ui_pitch_panel_entry PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(test_ui_pitch_panel_followups tests/test_pitch_panel_followups.cpp)
  target_link_libraries(test_ui_pitch_panel_followups PRIVATE sonora_ui_pitchentry sonora_ui_qt Qt6::Test)
  add_test(NAME ui_pitch_panel_followups COMMAND test_ui_pitch_panel_followups)
  set_tests_properties(ui_pitch_panel_followups PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(test_ui_pitch_panel_timing tests/test_pitch_panel_timing.cpp)
  target_link_libraries(test_ui_pitch_panel_timing PRIVATE sonora_ui_pitchentry sonora_ui_qt Qt6::Test)
  add_test(NAME ui_pitch_panel_timing COMMAND test_ui_pitch_panel_timing)
  set_tests_properties(ui_pitch_panel_timing PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(test_ui_pitch_align_sources tests/test_pitch_align_sources.cpp)
  target_link_libraries(test_ui_pitch_align_sources PRIVATE sonora_ui_pitchentry)
  add_test(NAME ui_pitch_align_sources COMMAND test_ui_pitch_align_sources)

  add_executable(test_ui_pitch_access tests/test_pitch_access.cpp)
  target_link_libraries(test_ui_pitch_access PRIVATE sonora_ui_pitchentry sonora_ui_qt Qt6::Test)
  target_compile_definitions(test_ui_pitch_access PRIVATE
    SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
  add_test(NAME ui_pitch_access COMMAND test_ui_pitch_access)
  set_tests_properties(ui_pitch_access PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(test_ui_pitch_take_audio tests/test_pitch_take_audio.cpp)
  target_link_libraries(test_ui_pitch_take_audio PRIVATE sonora_ui_pitchentry)
  add_test(NAME ui_pitch_take_audio COMMAND test_ui_pitch_take_audio)

  add_executable(test_ui_shell_reply_hook tests/test_shell_reply_hook.cpp)
  target_link_libraries(test_ui_shell_reply_hook PRIVATE sonora_ui_pitchentry sonora_ui_qt Qt6::Test)
  target_compile_definitions(test_ui_shell_reply_hook PRIVATE
    SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
  add_test(NAME ui_shell_reply_hook COMMAND test_ui_shell_reply_hook)
  set_tests_properties(ui_shell_reply_hook PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# The Open / start dashboard in the real QML: order, search, keyboard,
# double click, remove from list, the three actions.
add_executable(test_ui_open_dashboard_panel tests/test_open_dashboard_panel.cpp)
target_link_libraries(test_ui_open_dashboard_panel PRIVATE sonora_ui_qt sonora_ui_session sonora_session_files Qt6::Test)
target_compile_definitions(test_ui_open_dashboard_panel PRIVATE
  SONORA_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts"
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_open_dashboard_panel COMMAND test_ui_open_dashboard_panel)
set_tests_properties(ui_open_dashboard_panel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Tab / Ctrl+Tab to the next / previous clip boundary and recall by number
# (ADR-0295): the pure edge search, then the controller.
add_executable(test_ui_clip_edges tests/test_clip_edges.cpp)
target_link_libraries(test_ui_clip_edges PRIVATE sonora_ui_edit)
add_test(NAME ui_clip_edges COMMAND test_ui_clip_edges)

add_executable(test_ui_edit_navigation tests/test_edit_navigation.cpp)
target_link_libraries(test_ui_edit_navigation PRIVATE sonora_ui_session sonora_session_files)
add_test(NAME ui_edit_navigation COMMAND test_ui_edit_navigation)
set_tests_properties(ui_edit_navigation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Mix strips keep one geometry when some tracks are in a group.
add_executable(test_ui_mix_group_align tests/test_mix_group_align.cpp)
target_link_libraries(test_ui_mix_group_align PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_mix_group_align COMMAND test_ui_mix_group_align)
set_tests_properties(ui_mix_group_align PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# The group override (ui.group_override_modifier): Ctrl+Shift moves one track
# alone, latched at the press; Record leaves the group UI; the row icons.
add_executable(test_ui_group_override tests/test_group_override.cpp)
target_include_directories(test_ui_group_override PRIVATE src)
target_link_libraries(test_ui_group_override PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_group_override COMMAND test_ui_group_override)
set_tests_properties(ui_group_override PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(test_ui_group_icons tests/test_group_icons.cpp)
target_link_libraries(test_ui_group_icons PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_group_icons PRIVATE
  SONORA_TEST_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts"
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_group_icons COMMAND test_ui_group_icons)
set_tests_properties(ui_group_icons PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# The Edit menu (EditMenu.qml, MenuList.qml): sections, submenus, the
# profile's key on each row, dimmed rows, keyboard navigation.
add_executable(test_ui_edit_menu tests/test_edit_menu.cpp)
target_include_directories(test_ui_edit_menu PRIVATE src)
target_link_libraries(test_ui_edit_menu PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_edit_menu PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_edit_menu COMMAND test_ui_edit_menu)
set_tests_properties(ui_edit_menu PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# The File, Track, Setup and playlist menus in the Edit menu's layout
# (MenuPopup.qml on MenuList.qml): inside the window at 1080p and 720p,
# every row of the old list present, the old item count.
foreach(menu file track setup playlist)
  add_executable(test_ui_${menu}_menu tests/test_${menu}_menu.cpp)
  target_include_directories(test_ui_${menu}_menu PRIVATE src tests)
  target_link_libraries(test_ui_${menu}_menu PRIVATE sonora_ui_qt Qt6::Test)
  target_compile_definitions(test_ui_${menu}_menu PRIVATE
    SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
  add_test(NAME ui_${menu}_menu COMMAND test_ui_${menu}_menu)
  set_tests_properties(ui_${menu}_menu PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                       FAIL_REGULAR_EXPRESSION "Binding loop")
endforeach()

# Missing audio files (ADR-0301): notice entries with Locate and Skip.
include(missing_media.cmake)
include(unused_media.cmake)
include(tone_match.cmake)
include(mix_balance.cmake)
include(master_assistant.cmake)
include(finisher_tips.cmake)
include(master_console.cmake)
include(vocal_glue.cmake)
include(guitar_rebuild.cmake)
include(guitar_layer.cmake)
include(drum_kit.cmake)
include(root_map.cmake)
include(sync_tracks.cmake)
include(agent.cmake)
include(click_strip.cmake)
include(loudness_monitor.cmake)
# Listen on Phone (ADR-0361): the switch over sonora-phone and its QR code.
include(phone_share.cmake)

# The Mix Assistant and Settings > Assistant (ADR-0307, interface half).
include(assistant.cmake)

# Last: forces the offscreen platform on every test above.
include(headless_tests.cmake)

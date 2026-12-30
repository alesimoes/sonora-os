// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window's insert slots for QML: InsertController behind a QObject.
// QML names a slot by display track and slot (0 for A); an insert id never
// reaches QML, so a panel left open follows its insert across a move.
//
// Fed by ShellModel's one tick (catalog, faults, the state block's insert
// flags, through ShellModel::PluginSinks) and by SessionModel's change
// signals; every edit goes through the TimelineDocument and reports
// through SessionModel, so a refused insert edit reaches the status line
// the way a refused region edit does.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>

#include "drum_kit_panel.h"
#include "insert_controller.h"
#include "insert_editor_controller.h"
#include "insert_graphs.h"
#include "insert_key_controller.h"
#include "insert_preset_view.h"
#include "panel_layout.h"
#include "trim_files.h"
#include "trim_text.h"

namespace sonora::ui {

class SessionModel;

class InsertModel : public QObject {
    Q_OBJECT
    // [{latency, latencyText, slots: [10 x {present, letter, name, active,
    // bypass, faulted, missing, restarting, running, fault}]}], one per
    // display track.
    Q_PROPERTY(QVariantList strips READ strips NOTIFY changed)
    Q_PROPERTY(bool hasCatalog READ hasCatalog NOTIFY changed)
    // The chooser's group headings that have a plugin for its track (ADR-0249).
    Q_PROPERTY(QStringList categories READ categories NOTIFY browserChanged)
    // "Show all formats": also list plugins that do not fit the track, dimmed
    // with the reason. Off each time the chooser opens.
    Q_PROPERTY(bool showAllFormats READ showAllFormats WRITE setShowAllFormats NOTIFY browserChanged)
    Q_PROPERTY(QString compensationText READ compensationText NOTIFY changed)
    // The compensation is clamped at its maximum: the inserts need more.
    Q_PROPERTY(bool compensationShort READ compensationShort NOTIFY changed)
    Q_PROPERTY(bool pluginsDisabled READ pluginsDisabled NOTIFY changed)

    // The plugin chooser.
    Q_PROPERTY(bool browserOpen READ browserOpen NOTIFY browserChanged)
    Q_PROPERTY(QString browserTitle READ browserTitle NOTIFY browserChanged)
    Q_PROPERTY(int browserTrack READ browserTrack NOTIFY browserChanged)

    // The generic parameter panel.
    Q_PROPERTY(bool panelOpen READ panelOpen NOTIFY panelChanged)
    Q_PROPERTY(int panelTrack READ panelTrack NOTIFY panelChanged)
    Q_PROPERTY(int panelSlot READ panelSlot NOTIFY panelChanged)
    Q_PROPERTY(QString panelTitle READ panelTitle NOTIFY panelChanged)
    Q_PROPERTY(QString panelSubtitle READ panelSubtitle NOTIFY panelChanged)
    Q_PROPERTY(QVariantMap panelSlotInfo READ panelSlotInfo NOTIFY panelChanged)
    // [{key, name, control ("knob", "toggle", "choices"), steps, labels,
    // origin, defaultPosition}]: what the controls are. Apart from the
    // values, so a knob being dragged is not rebuilt under the hand.
    Q_PROPERTY(QVariantList panelParams READ panelParams NOTIFY panelChanged)
    // {key: {text, position, step}}: where they stand.
    Q_PROPERTY(QVariantMap panelValues READ panelValues NOTIFY panelValuesChanged)
    // The console units on the strips (insert_model_strip_units.cpp): per
    // strip, [{slot, kind, active, bypass, values, curve, grValid, gr}].
    Q_PROPERTY(QVariantList stripUnits READ stripUnits NOTIFY stripUnitsChanged)
    // The console units' faces in the modern colours; remembered.
    Q_PROPERTY(bool consoleModern READ consoleModern WRITE setConsoleModern NOTIFY consoleModernChanged)
    Q_PROPERTY(QString panelNote READ panelNote NOTIFY panelChanged)
    // The hardware-style faceplate of the panel's plug-in ("lume", "talon",
    // "aurea"; plugin_faceplate.h), or "" for the generic panel alone.
    Q_PROPERTY(QString panelFaceplate READ panelFaceplate NOTIFY panelChanged)
    // The native processor behind the faceplate ("opto", "eq"...): the key of
    // the plug-in's help (plugin_help_model.h); "" when there is no faceplate.
    Q_PROPERTY(QString panelNative READ panelNative NOTIFY panelChanged)
    // The table a "rack" faceplate is laid out from (FaceplateRack.qml):
    // {product, line, top, bottom, ink, finish, units, look, meter,
    //  controls: [{key, label, kind, row, marks}], covered}; empty otherwise.
    Q_PROPERTY(QVariantMap panelFaceSpec READ panelFaceSpec NOTIFY panelChanged)
    // The same controls grouped as the plugin declares (ADR-0057):
    // [{name, params: [panelParams entries]}], in the order each section
    // first appears; a plugin that declares none has one section, unnamed.
    Q_PROPERTY(QVariantList panelSections READ panelSections NOTIFY panelChanged)
    // What the plugin publishes: [{id, name, unit, kind ("gain_reduction",
    // "input", "output", "other"), min, max}] and [{id, name, xUnit, yUnit,
    // xLog, xMin, xMax, yMin, yMax, points}], apart from their values.
    // The banded panel's view (band_view.h, ADR-0308): {active: false} for a
    // plug-in that declares no band layout.
    Q_PROPERTY(QVariantMap panelBands READ panelBands NOTIFY bandsChanged)
    // The parameters no band owns, as sections (panelSections' shape). Kept
    // apart from panelBands, which is rebuilt with every value that moves:
    // this changes only when the set of parameters does.
    Q_PROPERTY(QVariantList panelBandGlobals READ panelBandGlobals NOTIFY bandGlobalsChanged)
    // The trim faceplate's view (trim_view.h, ADR-0345): {active: false} for a
    // plug-in that declares no trim layout. Rebuilt with every frame.
    Q_PROPERTY(QVariantMap panelTrim READ panelTrim NOTIFY trimChanged)
    // The kit of an AS Drum Trigger insert (drum_kit_panel.h, ADR-0400).
    Q_PROPERTY(QObject* drumKit READ drumKit CONSTANT)
    Q_PROPERTY(QVariantList panelMeters READ panelMeters NOTIFY panelChanged)
    Q_PROPERTY(QVariantList panelCurves READ panelCurves NOTIFY panelChanged)
    // {id: {valid, value, fraction, text}}: only what the last frame
    // published; "valid" false draws no bar (a meter at zero would read as
    // silence). And {id: [y...]} per curve, empty until one arrives.
    Q_PROPERTY(QVariantMap panelMeterValues READ panelMeterValues NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantMap panelCurveData READ panelCurveData NOTIFY telemetryChanged)
    // "none" (nothing declared), "waiting" (nothing yet), "live", "stopped"
    // (the last frame is over a second old).
    Q_PROPERTY(QString telemetryState READ telemetryState NOTIFY telemetryChanged)
    // The panel's live graphs (ADR-0272, docs/design/response-graphs.md).
    // "frequency", "transfer" or "none", and the curve's id; for a
    // frequency graph, [{number, name, freq, gain, q, bypassed, hasGain,
    // hasQ, hasOn, fMin, fMax, gMin, gMax, qMin, qMax}] per draggable band;
    // for a transfer graph, {available, value, min, max, knee,
    // kneeAvailable} of the threshold.
    Q_PROPERTY(QString panelGraphKind READ panelGraphKind NOTIFY graphLayoutChanged)
    Q_PROPERTY(QString panelGraphCurve READ panelGraphCurve NOTIFY graphLayoutChanged)
    // "shape" and "decay" are the modulation and delay graphs (slice D); the
    // aux curve's id is the harmonics beside a transfer curve, or the right
    // channel beside a shape or decay; empty when there is none.
    Q_PROPERTY(QString panelGraphAux READ panelGraphAux NOTIFY graphLayoutChanged)
    Q_PROPERTY(QVariantList panelNodes READ panelNodes NOTIFY graphLayoutChanged)
    Q_PROPERTY(QVariantMap panelThreshold READ panelThreshold NOTIFY graphLayoutChanged)
    // {live, spectrumPre, spectrumPost, grHistory, hasGr, gr, hasLevel, in,
    // out, other: {meter id: value}} (the plugin's own meters, like an LFO's phase): the latest frame's graph sections and the meters the views
    // read. Spectrum values are dB full scale on kSpectrumBins log bins.
    Q_PROPERTY(QVariantMap panelGraphData READ panelGraphData NOTIFY telemetryChanged)
    // Whether an editor showing the graphs is on screen: the spectrum is
    // watched only while it is (a hidden or minimised window stops it).
    Q_PROPERTY(bool graphsVisible READ graphsVisible WRITE setGraphsVisible NOTIFY graphsVisibleChanged)
    // A/B compare: "A" or "B".
    Q_PROPERTY(QString compareSlot READ compareSlot NOTIFY compareChanged)
    // The presets of the panel's plug-in (ADR-0393): {available, label,
    // currentId, userId, userName, entries: MenuList rows with a presetId};
    // only "available" (false) for a plug-in that is not one of ours.
    Q_PROPERTY(QVariantMap panelPresets READ panelPresets NOTIFY presetsChanged)
    // The panel's insert's own editor (ADR-0088): {available, state
    // ("closed", "opening", "open", "failed"), banner ("none", "opening",
    // "open", "unsupported", "closed"), text, offerGeneric}.
    Q_PROPERTY(QVariantMap panelEditor READ panelEditor NOTIFY editorChanged)
    // The panel's width (clamped to the Theme's min and max, remembered) and a
    // counter that moves whenever a section is folded or opened, so a binding
    // on sectionCollapsed() re-reads it (ADR-0304).
    Q_PROPERTY(int panelWidth READ panelWidth NOTIFY layoutChanged)
    Q_PROPERTY(int layoutRevision READ layoutRevision NOTIFY layoutChanged)

public:
    InsertModel(TimelineDocument& doc, SessionModel& session, QObject* parent = nullptr);

    InsertController& controller() { return ctl_; }

    // Where the panel's width and folded sections are remembered; memory
    // only until the application hands in the QSettings one. Not owned.
    void setPanelSettings(PanelSettings* settings) { settings_ = settings != nullptr ? settings : &memory_settings_; }
    // Where the presets come from and are saved. Not owned; null (the default,
    // and every test that does not ask for them): no preset bar.
    void setPresetLibrary(presets::ParamPresetLibrary* library);
    QVariantMap panelPresets() const { return panel_presets_; }
    // insert_model_presets.cpp. reloadPresets reads the files again (another
    // window may have saved one). loadPreset is one undo step. savePreset
    // answers {ok, taken, why}: `taken` when the user already has that name
    // and `replace` was not given. deletePreset answers why not, or "".
    Q_INVOKABLE void reloadPresets();
    Q_INVOKABLE void loadPreset(const QString& id);
    Q_INVOKABLE QVariantMap savePreset(const QString& name, bool replace);
    Q_INVOKABLE QString deletePreset(const QString& id);
    int panelWidth() const { return clamp_panel_width(settings_->width()); }
    int layoutRevision() const { return layout_revision_; }
    Q_INVOKABLE void setPanelWidth(int width);
    Q_INVOKABLE bool sectionCollapsed(const QString& section) const;
    Q_INVOKABLE void setSectionCollapsed(const QString& section, bool collapsed);

    // From ShellModel's tick.
    void onCatalog(const api::PluginCatalog& c);
    void onFault(uint64_t insert, const std::string& text);
    void onFrame(const EngineFrame& f, bool alive);
    // A new connection to the engine: its replay of standing faults follows.
    void onLinkReplaced();

    QVariantList strips() const { return strips_; }
    QVariantList stripUnits() const { return strip_units_; }
    bool consoleModern() const;
    void setConsoleModern(bool on);
    // A section chip of a strip's compact view: one step of the two, as one edit.
    Q_INVOKABLE void toggleStripSection(int strip, int slot, const QString& key);
    // Another insert of the panel's strip that plays a cabinet: {slot, name},
    // empty for none. `head_off`: the panel's amp is its cabinet alone, so an
    // AS Cab before it doubles it as one after does.
    Q_INVOKABLE QVariantMap otherCabinet(bool head_off) const;
    bool hasCatalog() const { return ctl_.has_catalog(); }
    QStringList categories() const;
    bool showAllFormats() const { return show_all_formats_; }
    void setShowAllFormats(bool on);
    QString compensationText() const;
    bool compensationShort() const { return ctl_.compensation_shortfall() > 0; }
    bool pluginsDisabled() const { return ctl_.plugins_disabled(); }

    bool browserOpen() const { return browser_track_ >= 0; }
    QString browserTitle() const;
    int browserTrack() const { return browser_track_; }

    bool panelOpen() const { return panel_insert_ != kNoId; }
    int panelTrack() const { return panel_track_; }
    int panelSlot() const { return panel_slot_; }
    QString panelTitle() const { return panel_title_; }
    QString panelSubtitle() const { return panel_subtitle_; }
    QVariantMap panelSlotInfo() const { return panel_slot_info_; }
    QVariantList panelParams() const { return panel_params_; }
    QVariantMap panelValues() const { return panel_values_; }
    QString panelNote() const { return panel_note_; }
    QString panelFaceplate() const { return panel_faceplate_; }
    QString panelNative() const { return panel_native_; }
    QVariantMap panelFaceSpec() const { return panel_face_spec_; }
    QVariantList panelSections() const { return panel_sections_; }
    QVariantMap panelBands() const { return panel_bands_; }
    QVariantMap panelTrim() const { return panel_trim_; }
    DrumKitPanel* drumKit() { return &drum_kit_; }
    QVariantList panelBandGlobals() const { return panel_band_globals_; }
    QVariantList panelMeters() const { return panel_meters_; }
    QVariantList panelCurves() const { return panel_curves_; }
    QVariantMap panelMeterValues() const { return meter_values_; }
    QVariantMap panelCurveData() const { return curve_data_; }
    QString telemetryState() const { return telemetry_state_; }
    QString panelGraphKind() const { return graph_kind_; }
    QString panelGraphCurve() const { return graph_curve_; }
    QString panelGraphAux() const { return graph_aux_; }
    QVariantList panelNodes() const { return graph_nodes_; }
    QVariantMap panelThreshold() const { return graph_threshold_; }
    QVariantMap panelGraphData() const { return graph_data_; }
    bool graphsVisible() const { return graphs_visible_; }
    void setGraphsVisible(bool visible);
    // Where plugin.graph.watch / unwatch go, and whether the engine
    // announced plugin.graphs.
    void setGraphLink(GraphWatch::Sender send, GraphWatch::Capability available);
    // The graph gestures (insert_model_graphs.cpp). A node is a band of the
    // frequency graph by its number; every one goes through the ordinary
    // parameter path, so it is undoable and automation-aware. Move sets as
    // the pointer goes; End records the gesture.
    Q_INVOKABLE void graphNodeMove(int number, qreal hz, qreal db);
    Q_INVOKABLE void graphNodeEnd();
    Q_INVOKABLE void graphNodeWheel(int number, int steps);
    Q_INVOKABLE void graphNodeToggle(int number);
    Q_INVOKABLE void graphNodeReset(int number);
    Q_INVOKABLE void graphThresholdMove(qreal db, bool fine);
    QString compareSlot() const;

    // From ShellModel's tick, one PluginTelemetry frame of the engine.
    void onTelemetry(const api::PluginTelemetry& t);
    // Plug-in editors (insert_model_editor.cpp): where the commands go, and
    // whether the engine announced plugin.editor; then each PluginEditor
    // event from the tick.
    void setEditorLink(InsertEditorController::Sender send, InsertEditorController::Capability available);
    void onEditorEvent(const EngineEvent& e);
    InsertEditorController& editors() { return editor_; }
    QVariantMap panelEditor() const;
    // The panel's Editor button, and putting its held banner away.
    Q_INVOKABLE void toggleEditor();
    Q_INVOKABLE void dismissEditorBanner();
    // For tests: the clock the staleness of a frame is judged by, in ns.
    void setClock(std::function<uint64_t()> now) { now_ns_ = std::move(now); }
    // The panel's A/B button: plays the other parameter set (see
    // InsertController::compare_toggle). The insert's own bypass is the
    // header's other button (toggleBypass).
    Q_INVOKABLE void toggleCompare();

    // A click on a slot, with the mouse's modifiers: an empty slot opens the
    // chooser; Ctrl-click bypasses, Ctrl+Start-click makes it inactive or
    // active, a plain click opens the parameter panel.
    Q_INVOKABLE void slotClicked(int track, int slot, int modifiers);
    // A drag let go on another slot: moves it, or copies it with `copy`
    // (Alt held at the drop).
    Q_INVOKABLE void dropInsert(int fromTrack, int fromSlot, int toTrack, int toSlot, bool copy);
    Q_INVOKABLE void toggleBypass(int track, int slot);
    Q_INVOKABLE void setActive(int track, int slot, bool active);
    Q_INVOKABLE void remove(int track, int slot);
    // The side-chain key chooser (ADR-0058): [{bus, name, current}], empty
    // for a plugin without a key input; setKey is one undo step, a refusal
    // is held in the window (the routing notice).
    Q_INVOKABLE QVariantList keyChoices(int track, int slot) const;
    Q_INVOKABLE void setKey(int track, int slot, const QString& busId);

    // [{index, name, vendor, format, channels, host, category, group, refusal}]
    // for the chooser's track; `host` is "Windows (Wine)" for a plug-in
    // bridged by yabridge, empty for a native one.
    Q_INVOKABLE QVariantList browse(const QString& category, const QString& search) const;
    // Catalog indices the chooser hides because they do not fit its track,
    // for the same group and search; empty while every format is shown.
    Q_INVOKABLE QVariantList hiddenIndexes(const QString& category, const QString& search) const;
    // Opens the chooser on a slot; on a slot that holds an insert it
    // replaces that insert.
    Q_INVOKABLE void openBrowser(int track, int slot);
    Q_INVOKABLE void closeBrowser();
    // Puts catalog plugin `index` in the chooser's slot. False (and the
    // reason on the status line) when it cannot go there.
    Q_INVOKABLE bool choose(int index);

    Q_INVOKABLE void openPanel(int track, int slot);
    Q_INVOKABLE void closePanel();
    // Escape: closes the chooser if it is open, else the panel. False when
    // neither is, so the key goes on to the profile.
    bool dismissTopmost();
    // The panel's controls: a slider gesture, a step chosen, the default.
    Q_INVOKABLE void paramBegin();
    Q_INVOKABLE void paramPosition(const QString& key, qreal position);
    Q_INVOKABLE void paramEnd();
    Q_INVOKABLE void paramStep(const QString& key, int step);
    Q_INVOKABLE void paramReset(const QString& key);
    // A value typed into the readout: read with the parameter's own unit and
    // range (insert_param_text.h), one gesture. False, with the reason held
    // as the routing notice, when it cannot be read or is out of range.
    Q_INVOKABLE bool paramSetText(const QString& key, const QString& text);

    // insert_model_bands.cpp: the banded panel's crossovers, by index (0 is
    // the lowest). Each keeps a third of an octave from its neighbours and
    // inside its own range. Set moves while a gesture is open (paramBegin,
    // paramEnd); the others are a gesture of their own.
    Q_INVOKABLE void bandCrossoverSet(int index, qreal hz);
    Q_INVOKABLE void bandCrossoverStep(int index, qreal octaves);
    Q_INVOKABLE void bandCrossoverLimit(int index, bool high);
    Q_INVOKABLE void bandCrossoverReset(int index);
    // A typed frequency ("150", "1.2k", "1200 Hz"). Empty when it was taken;
    // else why not, for the field to show while it stays open.
    Q_INVOKABLE QString bandCrossoverType(int index, const QString& text);

    // insert_model_trim.cpp (ADR-0345): the target file of a trim panel. The
    // link is where plugin.file.get / set go, and whether the engine announced
    // plugin.files; with none the File button stays hidden. onTrimReply gets
    // the reply of either command.
    void setTrimLink(TrimFiles::Link link);
    bool onTrimReply(uint64_t seq, bool ok, const std::string& message);
    // `path` is absolute; empty returns the plug-in's default target.
    Q_INVOKABLE void trimChooseFile(const QString& path);
    Q_INVOKABLE void trimClearFile();
    // The Learn / Analyze button (trim_learn.h), and back to following.
    Q_INVOKABLE void trimLearn();
    Q_INVOKABLE void trimUnlock();

    Q_INVOKABLE QString latencyText(qreal frames) const;
    // strip_plugin_name(), what a strip's slot reads.
    Q_INVOKABLE QString stripName(const QString& name) const {
        return QString::fromStdString(strip_plugin_name(name.toStdString()));
    }
    // short_plugin_name(), for a slot `chars` characters wide.
    Q_INVOKABLE QString shortName(const QString& name, int chars) const {
        return QString::fromStdString(
            short_plugin_name(name.toStdString(), static_cast<std::size_t>(std::max(1, chars))));
    }

signals:
    void changed();
    void presetsChanged();
    // The panel turned to another insert, or closed.
    void panelInsertChanged();
    void browserChanged();
    void panelChanged();
    void panelValuesChanged();
    void telemetryChanged();
    void stripUnitsChanged();
    void consoleModernChanged();
    void compareChanged();
    void editorChanged();
    void graphLayoutChanged();
    void bandsChanged();
    void trimChanged();
    void bandGlobalsChanged();
    void graphsVisibleChanged();
    void layoutChanged();

private:
    void refresh();
    void refreshPanel();
    void refreshStripUnits();
    // insert_model_presets.cpp: which preset the insert stands at, and the
    // library's list for the panel's plug-in.
    void refreshPresets();
    void readPresets(const api::PluginInfo* plugin);
    QVariantList presetEntries(const PresetRow* at) const;
    // insert_model_bands.cpp
    void refreshBands(const QVariantList& params);
    bool setCrossover(int index, double hz, bool end_gesture);
    // The active crossover `key` is, or -1 (band_view.h, band_crossover_index).
    int crossoverIndex(const api::PluginInfo& plugin, const std::string& key) const;
    void writeLearn(bool off);
    // insert_model_trim.cpp: rebuilds panelTrim; `push` adds the current
    // frame to the saturation history first (a new frame, not a redraw).
    void refreshTrim(bool push);
    void resetTrimHistory();
    float valueOf(const api::PluginParam& p) const { return ctl_.value(panel_insert_, p); }
    // Meters and curves of the panel's insert from its latest frame.
    void refreshTelemetry();
    // insert_model_graphs.cpp: the layout (kind, nodes, threshold) from the
    // catalog and the values, the telemetry sections, and the watch.
    void refreshGraphs();
    bool refreshGraphData(const api::PluginTelemetry* frame, const api::PluginInfo* plugin);
    void syncGraphWatch();
    bool find_band(int number, GraphBand& out) const;
    // The plugin's own nodes when its frames carry them, the key-suffix
    // guess otherwise (a plugin without a response model).
    std::vector<GraphBand> panel_bands(const api::PluginInfo& plugin, const std::string& curve_id) const;
    GraphThreshold panel_threshold(const api::PluginInfo& plugin) const;
    bool set_graph_param(const api::PluginParam& p, float value);
    bool report(bool ok, const std::string& why);
    // Finds the panel's insert again after the document changed; closes the
    // panel if it is gone.
    void locatePanel();

    InsertController ctl_;
    InsertKeyController key_{ctl_};
    InsertEditorController::Sender editor_send_;
    InsertEditorController::Capability editor_available_;
    InsertEditorController editor_{
        ctl_,
        [this](const std::string& c, const CommandContext& ctx) { return editor_send_ ? editor_send_(c, ctx) : 0; },
        [this]() { return editor_available_ && editor_available_(); }};
    SessionModel& session_;
    QVariantList strips_;
    QVariantList strip_units_;
    // The inserts in strip_units_: whose telemetry the strips draw.
    std::set<model::Id> unit_inserts_;
    QVariantMap summary_;   // the other properties, as last published
    int browser_track_ = -1;
    int browser_slot_ = -1;
    bool browser_replaces_ = false;
    bool show_all_formats_ = false;
    model::Id panel_insert_ = kNoId;
    int panel_track_ = -1;
    int panel_slot_ = -1;
    QString panel_title_, panel_subtitle_, panel_note_;
    QVariantMap panel_slot_info_;
    QVariantList panel_params_;
    QVariantMap panel_values_;
    QVariantList panel_sections_, panel_meters_, panel_curves_;
    QVariantMap panel_bands_;
    QVariantMap panel_trim_;
    TrimSatHistory trim_history_;
    model::Id trim_history_insert_ = kNoId;
    std::unique_ptr<TrimFiles> trim_files_;
    DrumKitPanel drum_kit_;
    QVariantList panel_band_globals_;
    QVariantMap meter_values_, curve_data_;
    QString telemetry_state_ = QStringLiteral("none");
    GraphWatch graph_watch_;
    bool graphs_visible_ = false;
    QString graph_kind_ = QStringLiteral("none"), graph_curve_, graph_aux_;
    QVariantList graph_nodes_;
    // The last frame's nodes, for graph_wire_insert_ only.
    std::vector<api::PluginGraphNode> graph_wire_nodes_;
    model::Id graph_wire_insert_ = kNoId;
    QVariantMap graph_threshold_, graph_data_;
    std::function<uint64_t()> now_ns_;
    // The panel's insert's catalog id: the kind its folded sections are kept under.
    QString panel_kind_;
    QString panel_faceplate_;
    QString panel_native_;
    QVariantMap panel_face_spec_;
    // insert_model_faceplate.cpp: the two above, from the panel's catalog entry.
    void refreshFaceplate(const api::PluginInfo* plugin);
    presets::ParamPresetLibrary* preset_library_ = nullptr;
    // Of the plug-in last read: its processor, its catalog id, its presets.
    std::string preset_native_, preset_kind_;
    presets::ParamPresetList preset_list_;
    std::vector<PresetRow> preset_rows_;
    // By insert, the preset last loaded or saved, for "<name> (edited)".
    std::map<model::Id, std::string> preset_last_;
    model::Id preset_insert_ = kNoId;
    QVariantMap panel_presets_;
    MemoryPanelSettings memory_settings_;
    PanelSettings* settings_ = &memory_settings_;
    int layout_revision_ = 0;
};

}  // namespace sonora::ui

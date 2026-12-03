// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2 of the Sync Tracks window (design 18.4, 18.8): "Align drums" and
// its kit preset, the kit list to confirm, the windows table, "Write the
// tempo map (N windows)" with "Restore the previous tempo", the run-overs
// (each a jump to its place) and the kit figures. Owned by
// SyncTracksController, which asks it for the runner's flags, whether the
// drums may be applied, and to write the map before the audio edits.
//
// Everything is off or empty until Align drums is switched on, and every
// window session starts that way. The tempo map is its own step: SetSettings
// is not undoable with the audio, so the map is submitted on the Undo Tempo
// stack before the one "Sync Tracks" Compound, and the map it replaced is
// kept for Restore. Restore refuses once the tempo was edited after.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <cstdint>
#include <functional>
#include <string>

#include "edit_controller.h"
#include "sonora/analyze/sync_tracks_report.h"
#include "sonora/ui_sync_tracks/sync_drums.h"
#include "sonora/ui_sync_tracks/sync_job.h"

namespace sonora::ui {

class SyncDrumsController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool alignDrums READ alignDrums NOTIFY changed)
    Q_PROPERTY(QString kitPreset READ kitPreset NOTIFY changed)  // minimal, natural or tight
    Q_PROPERTY(bool hasReport READ hasReport NOTIFY changed)
    Q_PROPERTY(QVariantList kit READ kit NOTIFY changed)  // {id, name, role, ticked, proposed, linked}
    Q_PROPERTY(bool kitConfirmed READ kitConfirmed NOTIFY changed)
    Q_PROPERTY(QString drumsLine READ drumsLine NOTIFY changed)
    Q_PROPERTY(QVariantList windows READ windows NOTIFY changed)  // {text, used}
    Q_PROPERTY(QString oneTempo READ oneTempo NOTIFY changed)
    Q_PROPERTY(int windowCount READ windowCount NOTIFY changed)
    Q_PROPERTY(bool writeTempoMap READ writeTempoMap NOTIFY changed)
    Q_PROPERTY(QString writeLabel READ writeLabel NOTIFY changed)
    Q_PROPERTY(bool canRestoreTempo READ canRestoreTempo NOTIFY changed)
    Q_PROPERTY(bool musicalWarning READ musicalWarning NOTIFY changed)
    Q_PROPERTY(QVariantList runovers READ runovers NOTIFY changed)  // {text, frame, fixed}
    Q_PROPERTY(QString figures READ figures NOTIFY changed)
    // The report in hand came from a run on the kit as confirmed now
    // (`--kit`): only then does the Review step show the drums' results.
    Q_PROPERTY(bool analysedOnKit READ analysedOnKit NOTIFY changed)

public:
    struct Host {
        std::function<bool()> busy;                         // the analysis or apply runs
        std::function<void(const std::string&)> notice;     // the window's held notice
        // A choice the analysis was made with changed (Align drums, its
        // preset, Write the tempo map): the window drops the stale report.
        std::function<void()> setup_changed;
    };

    SyncDrumsController(EditController& edit, Host host, QObject* parent = nullptr);

    bool alignDrums() const { return align_; }
    QString kitPreset() const { return QString::fromLatin1(ui_sync_tracks::kit_preset_name(preset_)); }
    bool hasReport() const { return has_report_; }
    QVariantList kit() const;
    bool kitConfirmed() const { return kit_.confirmed(); }
    QString drumsLine() const { return drums_line_; }
    QVariantList windows() const { return windows_; }
    QString oneTempo() const { return one_tempo_; }
    int windowCount() const { return window_count_; }
    bool writeTempoMap() const { return write_map_; }
    QString writeLabel() const;
    bool canRestoreTempo() const;
    bool musicalWarning() const;
    QVariantList runovers() const { return runovers_; }
    QString figures() const { return figures_; }
    bool analysedOnKit() const;

    Q_INVOKABLE void setAlignDrums(bool on);
    Q_INVOKABLE void setKitPreset(const QString& name);
    Q_INVOKABLE void setKitTicked(const QString& track_id, bool on);
    Q_INVOKABLE void confirmKit();
    Q_INVOKABLE void setWriteTempoMap(bool on);
    Q_INVOKABLE void restoreTempo();
    Q_INVOKABLE void locateRunover(int index);

    // A new window session: Phase 2 off, nothing of an earlier run kept.
    void reset();
    // A new analysis starts: the old report's tables go, the kit list stays.
    void clear_report();
    void take_report(const analyze::SyncReport& r);
    // Also remembers the kit the run is given, for analysedOnKit.
    void fill(ui_sync_tracks::SyncJobRequest& req);
    // Empty when Apply may go ahead as far as the drums are concerned.
    std::string apply_blocker(const analyze::SyncReport& r) const;
    // Writes the map when the box is on (its own step, before the audio);
    // true with nothing done when it is off.
    bool write_map_before_apply(const analyze::SyncReport& r, std::string& why);

signals:
    void changed();

private:
    bool locked() const { return host_.busy && host_.busy(); }
    std::vector<std::uint64_t> audio_ids() const;
    QString track_name(std::uint64_t id) const;
    void setup_changed();

    EditController& edit_;
    Host host_;
    bool align_ = false;
    ui_sync_tracks::KitPreset preset_ = ui_sync_tracks::KitPreset::minimal;
    ui_sync_tracks::KitList kit_;
    bool has_report_ = false;
    QString drums_line_, one_tempo_, figures_;
    QVariantList windows_, runovers_;
    int window_count_ = 0;
    bool write_map_ = false;
    ui_sync_tracks::TempoMemory memory_;
    std::vector<std::uint64_t> run_kit_;  // the --kit of the last run; empty: none was passed
};

}  // namespace sonora::ui

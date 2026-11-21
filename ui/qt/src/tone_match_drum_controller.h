// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the Tone Match Drum window (ADR-0325,
// docs/design/tone-match-drum.md). Wraps DrumMatchModel (ui/tone_match): the
// QML reads `view` and calls the invokables; every decision, string and
// enabled flag is the model's. The analyzer runs as a separate process
// through DrumRunner and is polled from a timer on the interface thread; the
// reference file and the hit finder run on worker threads. None is the audio
// thread, and nothing here waits for it.
//
// What the build lacks is off and says so, never on and doing nothing: with
// no hit extractor there is no hit strip, with no preview path there is no
// A/B and no hit playback. Opening the window starts from an empty model:
// nothing of a previous run or session stays.
#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <future>
#include <memory>

#include "insert_controller.h"
#include "sonora/ui_tone_match/drum_hits.h"
#include "sonora/ui_tone_match/drum_model.h"
#include "tone_match_drum_source.h"

class QQuickItem;

namespace sonora::ui {

struct ToneMatchDrumDeps {
    // Null: the production runner (sonora-analyze next to this binary).
    std::function<std::unique_ptr<ui_tone_match::DrumRunner>(std::string& why)> runner;
    ui_tone_match::HitFinder hit_finder;    // null: no hit detection in this build
    ui_tone_match::HitPreview hit_preview;  // null: no way to play a hit
    DrumSourceProvider source;              // null: the track's audio cannot be found
    bool stem_installed = false;
    std::string stem_name;                  // the stem model's manifest name, verbatim
    ui_tone_match::NcProbe nc;
    std::function<std::string()> session_dir;
    bool preview_available = false;         // the A/B render path exists
};

class ToneMatchDrumController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantList sections READ sections NOTIFY changed)
    Q_PROPERTY(QVariantMap panelValues READ panelValues NOTIFY changed)
    Q_PROPERTY(int selectedCard READ selectedCard NOTIFY changed)
    Q_PROPERTY(int layoutRevision READ layoutRevision NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList minPeaks READ minPeaks NOTIFY referenceChanged)
    Q_PROPERTY(QVariantList maxPeaks READ maxPeaks NOTIFY referenceChanged)
    Q_PROPERTY(QString helpText READ helpText CONSTANT)
    Q_PROPERTY(int track READ track NOTIFY changed)
    Q_PROPERTY(int appliedSlot READ appliedSlot NOTIFY changed)

public:
    explicit ToneMatchDrumController(InsertController& inserts, ToneMatchDrumDeps deps = {},
                                     QObject* parent = nullptr);
    ~ToneMatchDrumController() override;

    QVariantMap view() const { return view_; }
    QString title() const;
    QString notice() const { return notice_; }
    QVariantList sections() const { return sections_; }
    QVariantMap panelValues() const { return values_; }
    int selectedCard() const { return selected_; }
    int layoutRevision() const { return layout_revision_; }
    QVariantList minPeaks() const { return min_peaks_; }
    QVariantList maxPeaks() const { return max_peaks_; }
    QString helpText() const;
    int track() const { return track_; }
    int appliedSlot() const { return applied_slot_; }

    // A new window session on display track `track`: an empty model.
    Q_INVOKABLE void open(int track);
    Q_INVOKABLE void loadReference(const QString& path);
    Q_INVOKABLE void choosePrint(const QString& path);
    Q_INVOKABLE void clearPrint();
    Q_INVOKABLE void useSelection();
    Q_INVOKABLE void suggest();
    Q_INVOKABLE void useRegion();
    Q_INVOKABLE void dragStart(double seconds);
    Q_INVOKABLE void dragEnd(double seconds);
    Q_INVOKABLE void setClass(const QString& cls);   // "kick" | "snare"
    Q_INVOKABLE void setCase(const QString& id);     // "capture" | "isolated" | "mix"
    Q_INVOKABLE void setIsMix(bool mix);
    Q_INVOKABLE void setBackendStem(bool stem);
    Q_INVOKABLE void setGoodEnough(bool on);
    Q_INVOKABLE void toggleHit(int chip);
    Q_INVOKABLE void playHit(int chip);
    Q_INVOKABLE void match();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void applyNative();
    Q_INVOKABLE void setAb(const QString& choice);
    Q_INVOKABLE void setInContext(bool on);
    Q_INVOKABLE void selectCard(int card);
    Q_INVOKABLE void dismissNotice();

    // What InsertParamSection and InsertParamCell read of an insert model.
    Q_INVOKABLE bool sectionCollapsed(const QString& name) const { return collapsed_.contains(name); }
    Q_INVOKABLE void setSectionCollapsed(const QString& name, bool collapsed);
    Q_INVOKABLE void paramBegin() {}
    Q_INVOKABLE void paramEnd() {}
    Q_INVOKABLE void paramPosition(const QString& key, qreal position);
    Q_INVOKABLE void paramStep(const QString& key, int step);
    Q_INVOKABLE void paramReset(const QString& key);

    // Tests: runs the timer's work now.
    void pollNow() { poll(); }
    bool probing() const { return probe_.valid(); }
    bool finding_hits() const { return hits_job_.valid(); }
    ui_tone_match::DrumMatchModel& model() { return *model_; }

signals:
    void changed();
    void layoutChanged();
    void referenceChanged();
    void insertPanelRequested(int track, int slot);

private:
    struct HitJob {
        analyze::HitMap map;
        std::string error;
        bool ok = false;
        std::string path;
        double start = 0.0, end = 0.0;
        analyze::InstrumentClass cls = analyze::InstrumentClass::Kick;
    };

    void poll();
    void refresh();
    void set_notice(const std::string& text);
    void load_source();
    void launch_hit_job();
    void collect_hit_job();
    void start_run(ui_tone_match::DrumRequest req);
    void do_apply(bool native);
    const ui_tone_match::CellParam* find_cell(const QString& key) const;
    void edit(const QString& key, double value);
    ui_tone_match::DrumConfig make_config() const;

    InsertController& inserts_;
    ToneMatchDrumDeps deps_;
    std::unique_ptr<ui_tone_match::DrumMatchModel> model_;
    std::unique_ptr<ui_tone_match::DrumRunner> runner_;
    std::future<ui_tone_match::ReferenceInfo> probe_;
    std::future<HitJob> hits_job_;
    HitJob hits_launched_;     // what the running job was asked
    bool hits_failed_ = false; // the last job failed for hits_failed_key_
    HitJob hits_failed_key_;
    std::string hits_file_;    // the edited hit set handed to the analyzer
    std::string reference_path_;
    QTimer timer_;
    int track_ = -1;
    int selected_ = -1;
    int applied_slot_ = -1;
    int layout_revision_ = 0;
    QString notice_;
    QSet<QString> collapsed_;
    std::vector<ui_tone_match::CellSection> cells_;
    QVariantMap view_, values_;
    QVariantList sections_, min_peaks_, max_peaks_;
};

// Sets the window's `toneMatchDrum` property; the object is a child of
// `owner` and lives with it. Wires the track's audio from the root's
// `session` property when it has one.
ToneMatchDrumController* attach_tone_match_drum(QQuickItem* root, InsertController& inserts, QObject* owner);

}  // namespace sonora::ui

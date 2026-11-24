// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the Vocal Glue window (ADR-0312 Seat, ADR-0313 Harmony,
// docs/design/vocal-glue-window.md). Wraps HarmonyModel and SeatModel
// (ui/vocal_glue): the QML reads `seat` and `harmony` and calls the
// invokables; every decision, string and enabled flag is the models'. The
// analyzer runs as a separate process through VocalGlueRunner, polled from a
// timer on the interface thread; one job at a time. Nothing here waits for
// the audio thread, and the lead's file is only ever read.
//
// What the window needs of the session, and where it comes from:
//   - the lead as one audio file: the track's only region, which plays its
//     whole source from the start of the session (else the window says to
//     consolidate first, held, and starts nothing);
//   - the mix for the key: a file the operator chooses; without one the key
//     is read from the vocal alone and the window says so;
//   - Apply and Add as tracks: ordinary operations, each one undo step.
//
// A refusal the operator must see is `notice`, held until dismissed or the
// state changes, never the shell's 2.5 s status line. Opening the window
// starts from empty models: nothing of a previous run or session stays.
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

#include "audio_importer.h"
#include "edit_controller.h"
#include "insert_controller.h"
#include "sonora/ui_vocal_glue/seat_apply.h"
#include "sonora/ui_vocal_glue/harmony_model.h"
#include "sonora/ui_vocal_glue/seat_model.h"

class QQuickItem;

namespace sonora::ui {

class VocalGlueController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap seat READ seat NOTIFY changed)
    Q_PROPERTY(QVariantMap harmony READ harmony NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QString mixText READ mixText NOTIFY changed)
    Q_PROPERTY(QVariantList sections READ sections NOTIFY changed)
    Q_PROPERTY(QVariantMap panelValues READ panelValues NOTIFY changed)
    Q_PROPERTY(QString selectedBlock READ selectedBlock NOTIFY changed)
    Q_PROPERTY(int layoutRevision READ layoutRevision NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList minPeaks READ minPeaks NOTIFY referenceChanged)
    Q_PROPERTY(QVariantList maxPeaks READ maxPeaks NOTIFY referenceChanged)
    Q_PROPERTY(QString helpText READ helpText CONSTANT)
    Q_PROPERTY(int track READ track NOTIFY changed)
    Q_PROPERTY(int firstSlot READ firstSlot NOTIFY changed)

public:
    using RunnerFactory = std::function<std::unique_ptr<ui_vocal_glue::VocalGlueRunner>(std::string& why)>;

    struct Hooks {
        std::function<std::string()> session_folder;  // where the engine writes this session
        // Plays a file through the engine's preview path; null where there is
        // none, and then Preview is off and says so.
        std::function<bool(const std::string& path, std::string& why)> preview;
        // Where the voices are rendered; null: a unique folder in the temp dir.
        std::function<std::string()> job_folder;
    };

    VocalGlueController(InsertController& inserts, EditController& edit, Hooks hooks, RunnerFactory factory = {},
                        QObject* parent = nullptr);
    ~VocalGlueController() override;

    QVariantMap seat() const { return seat_; }
    QVariantMap harmony() const { return harmony_; }
    QString title() const;
    QString notice() const { return notice_; }
    QString mixText() const;
    QVariantList sections() const { return sections_; }
    QVariantMap panelValues() const { return values_; }
    QString selectedBlock() const { return selected_; }
    int layoutRevision() const { return layout_revision_; }
    QVariantList minPeaks() const { return min_peaks_; }
    QVariantList maxPeaks() const { return max_peaks_; }
    QString helpText() const;
    int track() const { return track_; }
    int firstSlot() const { return first_slot_; }

    // A new window session on display track `track` (-1: none chosen).
    Q_INVOKABLE void open(int track);
    Q_INVOKABLE void dismissNotice();
    Q_INVOKABLE void cancel();  // stops the running job; nothing else

    // ---- Seat ----
    Q_INVOKABLE void loadReference(const QString& path);
    Q_INVOKABLE void suggest();
    Q_INVOKABLE void useRegion();
    Q_INVOKABLE void dragStart(double seconds);
    Q_INVOKABLE void dragEnd(double seconds);
    Q_INVOKABLE void setIsolationOn(bool on);
    Q_INVOKABLE void analyse();
    Q_INVOKABLE void setChecked(const QString& block, bool checked);
    Q_INVOKABLE void selectBlock(const QString& block);
    Q_INVOKABLE void apply();

    // ---- Harmony ----
    Q_INVOKABLE void chooseMix(const QString& path);
    Q_INVOKABLE void detectKey();
    Q_INVOKABLE void setKey(int tonic, bool minor);
    Q_INVOKABLE void confirmKey();
    Q_INVOKABLE void useDetected();
    Q_INVOKABLE void setPreset(int preset);
    Q_INVOKABLE void setVoiceUse(int voice, bool use);
    Q_INVOKABLE void setDegree(int voice, int degree);
    Q_INVOKABLE void setLevel(int voice, double db);
    Q_INVOKABLE void setPan(int voice, double pan);
    Q_INVOKABLE void setTiming(int voice, double ms);
    Q_INVOKABLE void setCents(int voice, double cents);
    Q_INVOKABLE void addVoice();
    Q_INVOKABLE void setLowCut(double hz);
    Q_INVOKABLE void setFormant(double st);
    Q_INVOKABLE void render();
    Q_INVOKABLE void preview();
    Q_INVOKABLE void addAsTracks();

    // What InsertParamSection and InsertParamCell read of an insert model,
    // for the selected Seat block.
    Q_INVOKABLE bool sectionCollapsed(const QString& name) const { return collapsed_.contains(name); }
    Q_INVOKABLE void setSectionCollapsed(const QString& name, bool collapsed);
    Q_INVOKABLE void paramBegin() {}
    Q_INVOKABLE void paramEnd() {}
    Q_INVOKABLE void paramPosition(const QString& key, qreal position);
    Q_INVOKABLE void paramStep(const QString& key, int step);
    Q_INVOKABLE void paramReset(const QString& key);

    // Tests: runs the timer's work now.
    void pollNow() { poll(); }
    bool busy() const { return runner_ != nullptr || probe_.valid() || importing_; }
    bool probing() const { return probe_.valid(); }
    ui_vocal_glue::HarmonyModel& harmonyModel() { return *harmony_model_; }
    ui_vocal_glue::SeatModel& seatModel() { return *seat_model_; }

signals:
    void changed();
    void layoutChanged();
    void referenceChanged();
    void insertPanelRequested(int track, int slot);

private:
    enum class Job { None, DetectKey, Render, Analyse };

    void poll();
    void poll_import();
    void refresh();
    void set_notice(const std::string& text);
    bool resolve_lead(std::string& path, std::string& why) const;
    bool start_job(const ui_vocal_glue::JobRequest& req, Job job);
    ui_vocal_glue::HarmonyConfig harmony_config() const;
    ui_vocal_glue::SeatConfig seat_config() const;
    void refresh_session_facts();
    ui_vocal_glue::SeatSessionView session_view() const;
    const ui_tone_match::CellParam* find_cell(const QString& key) const;
    void edit_cell(const QString& key, double value);
    std::string folder() const { return hooks_.session_folder ? hooks_.session_folder() : std::string(); }

    InsertController& inserts_;
    EditController& edit_;
    Hooks hooks_;
    RunnerFactory factory_;
    std::unique_ptr<ui_vocal_glue::HarmonyModel> harmony_model_;
    std::unique_ptr<ui_vocal_glue::SeatModel> seat_model_;
    std::unique_ptr<ui_vocal_glue::VocalGlueRunner> runner_;
    Job job_ = Job::None;
    std::future<ui_tone_match::ReferenceInfo> probe_;
    AudioImporter importer_;
    bool importing_ = false;
    QTimer timer_;
    int track_ = -1;
    int first_slot_ = -1;
    std::string lead_path_, mix_path_, out_dir_;
    QString selected_;
    int layout_revision_ = 0;
    QString notice_;
    QSet<QString> collapsed_;
    std::vector<ui_tone_match::CellSection> cells_;
    QVariantMap seat_, harmony_, values_;
    QVariantList sections_, min_peaks_, max_peaks_;
};

// Sets the window's `vocalGlue` property; the caller keeps the result alive.
std::unique_ptr<VocalGlueController> attach_vocal_glue(QQuickItem* root, InsertController& inserts,
                                                       EditController& edit, VocalGlueController::Hooks hooks);

}  // namespace sonora::ui

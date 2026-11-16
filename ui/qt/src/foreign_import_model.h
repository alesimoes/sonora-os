// SPDX-License-Identifier: GPL-3.0-or-later
//
// File > Import > Session...: a foreign session (.ptx, .aaf, .omf, .mid)
// opened as a new Sonora session. The appliance has no file manager, so the
// panel browses for the file itself, names the new session (the source's name
// under the sessions folder by default), converts on a worker and then opens
// the result in the engine.
//
// What the panel never does is stay quiet: a format whose reader is not built
// is listed with the library it needs and the option that enables it, a
// refusal or a failed conversion is a held notice (`refusal`) until dismissed,
// and what the conversion dropped or approximated is shown as a report.
//
// The converter is an injected interface so the model is tested with a fake
// and without a disk; the real one calls the interchange library directly.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <future>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "sonora/interchange/foreign_import.h"

namespace sonora::ui {

class ForeignConverter {
public:
    virtual ~ForeignConverter() = default;
    virtual std::vector<interchange::FormatSupport> support() = 0;
    // Blocking; runs on the worker thread.
    virtual bool convert(const std::string& in, const std::string& dest,
                         interchange::ForeignImportResult& out,
                         const interchange::ForeignProgress& progress) = 0;
};

// The library call, not a subprocess.
class InterchangeConverter : public ForeignConverter {
public:
    std::vector<interchange::FormatSupport> support() override;
    bool convert(const std::string& in, const std::string& dest,
                 interchange::ForeignImportResult& out,
                 const interchange::ForeignProgress& progress) override;
};

class ForeignImportModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString folder READ folder NOTIFY browseChanged)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY browseChanged)
    Q_PROPERTY(QVariantList places READ places NOTIFY browseChanged)
    Q_PROPERTY(QVariantList formats READ formats NOTIFY browseChanged)
    Q_PROPERTY(QString source READ source NOTIFY sourceChanged)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY sourceChanged)
    Q_PROPERTY(QString destination READ destination NOTIFY sourceChanged)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY sourceChanged)
    Q_PROPERTY(QString sourceProblem READ sourceProblem NOTIFY sourceChanged)
    Q_PROPERTY(bool canImport READ canImport NOTIFY sourceChanged)
    Q_PROPERTY(bool discard READ discard WRITE setDiscard NOTIFY sourceChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY progressChanged)
    Q_PROPERTY(QString refusal READ refusal NOTIFY refusalChanged)
    Q_PROPERTY(bool done READ done NOTIFY resultChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY resultChanged)
    Q_PROPERTY(QStringList report READ report NOTIFY resultChanged)
    Q_PROPERTY(bool opened READ opened NOTIFY resultChanged)

public:
    struct Hooks {
        std::function<QString()> sessions_dir;
        std::function<bool()> recording;
        // Opens the new session in the engine; false with `why` when refused.
        std::function<bool(const QString& file, bool discard, std::string& why)> open_session;
    };

    ForeignImportModel(ForeignConverter& converter, Hooks hooks, QObject* parent = nullptr);
    ~ForeignImportModel() override;

    QString folder() const { return folder_; }
    QVariantList entries() const { return entries_; }
    QVariantList places() const;
    // [{extension, label, available, note}]: every format, and for one that is
    // not built, the library it needs and how to enable it.
    QVariantList formats() const;
    QString source() const { return source_; }
    QString name() const { return name_; }
    QString destination() const;
    QString nameProblem() const;
    // Why the chosen file cannot be imported with this build, or empty.
    QString sourceProblem() const;
    bool canImport() const;
    bool discard() const { return discard_; }
    void setDiscard(bool on);
    void setName(const QString& name);
    bool busy() const { return running_; }
    int progress() const;  // 0..100, or -1 when the step has no count
    QString stage() const;
    QString refusal() const { return refusal_; }
    bool done() const { return done_; }
    QString summary() const { return summary_; }
    QStringList report() const { return report_; }
    bool opened() const { return opened_; }

    // The panel opens: browsing from the sessions folder, nothing chosen, the
    // last import's report gone (it belonged to the session before).
    Q_INVOKABLE void show();
    Q_INVOKABLE void open(const QString& folder);
    Q_INVOKABLE void up();
    Q_INVOKABLE void choose(const QString& file);
    // Converts on a worker, then opens the result. False when refused.
    Q_INVOKABLE bool startImport();
    // After a refused open (unsaved edits...), try again with `discard` set.
    Q_INVOKABLE bool openImported();
    Q_INVOKABLE void dismissRefusal() { setRefusal(QString()); }

    // Waits for the worker and concludes, as the poll would. Tests.
    bool finishNow();
    void poll();

signals:
    void browseChanged();
    void sourceChanged();
    void busyChanged();
    void progressChanged();
    void refusalChanged();
    void resultChanged();
    // The new session is open in the engine.
    void imported(const QString& file);

private:
    void list();
    void setRefusal(const QString& why);
    void conclude();
    bool open_result();

    ForeignConverter& converter_;
    Hooks hooks_;
    std::vector<interchange::FormatSupport> support_;
    QString folder_, source_, name_;
    QVariantList entries_;
    bool name_edited_ = false;
    bool discard_ = false;
    bool running_ = false;
    bool done_ = false;
    bool opened_ = false;
    QString refusal_, summary_;
    QStringList report_;
    QString converted_file_;

    std::future<bool> job_;
    interchange::ForeignImportResult result_;
    mutable std::mutex mutex_;  // the worker's stage and counts
    std::string stage_;
    int done_count_ = 0, total_count_ = 0;
    QTimer timer_;
};

}  // namespace sonora::ui

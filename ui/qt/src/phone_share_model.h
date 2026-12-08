// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setup > Listen on Phone (ADR-0361 section 4): the switch that runs
// sonora-phone, and what it says on its stdout (READY url=, LISTENERS n,
// AUDIO ok|none, ERROR text). Off at every launch and never saved. The helper
// keeps its address between runs; newAddress() asks it for another. Switching
// off closes the helper's stdin, which ends it, and kills it after 2 s if it
// has not gone; an exit nobody asked for turns the switch off and shows why.
// The process is behind PhoneProcess so tests drive a fake.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

namespace sonora::ui {

class PhoneProcess {
public:
    virtual ~PhoneProcess() = default;
    // Set by the model before start().
    std::function<void(const QString& line)> on_line;
    std::function<void(int code)> on_exit;   // also when it could not start

    virtual void start(const QString& program, const QStringList& arguments) = 0;
    virtual void write_line(const QString& line) = 0;
    virtual void close_input() = 0;
    virtual void kill() = 0;
    virtual bool running() const = 0;
};

class PhoneShareModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY openChanged)
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY stateChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)
    Q_PROPERTY(QString url READ url NOTIFY stateChanged)
    Q_PROPERTY(int listeners READ listeners NOTIFY stateChanged)
    Q_PROPERTY(bool audio READ audio NOTIFY stateChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY stateChanged)
    Q_PROPERTY(int qrSize READ qrSize NOTIFY stateChanged)
    // Row-major, '1' dark and '0' light, qrSize * qrSize characters.
    Q_PROPERTY(QString qrModules READ qrModules NOTIFY stateChanged)

public:
    // Runs `ms` later; QTimer in the application, captured in tests.
    using Later = std::function<void(int ms, std::function<void()> run)>;

    struct Config {
        QString program;    // the helper, beside the running binary
        bool available = false;
        QString endpoint;   // the engine's control socket
    };

    PhoneShareModel(Config config, std::unique_ptr<PhoneProcess> process, Later later = nullptr,
                    QObject* parent = nullptr);
    ~PhoneShareModel() override;

    bool available() const { return config_.available; }
    bool open() const { return open_; }
    void setOpen(bool open);
    bool on() const { return on_; }
    void setOn(bool on);
    bool ready() const { return !url_.isEmpty(); }
    QString url() const { return url_; }
    int listeners() const { return listeners_; }
    bool audio() const { return audio_; }
    QString problem() const { return problem_; }
    int qrSize() const { return qr_size_; }
    QString qrModules() const { return qr_modules_; }
    // Replaces the address: every phone that has the old one is cut off.
    Q_INVOKABLE void newAddress();

signals:
    void openChanged();
    void stateChanged();

private:
    void onLine(const QString& line);
    void onExit(int code);
    void clearRun();

    Config config_;
    std::unique_ptr<PhoneProcess> process_;
    Later later_;
    bool open_ = false;
    bool on_ = false;
    bool stopping_ = false;
    unsigned run_ = 0;   // which start a delayed kill belongs to
    QString url_;
    int listeners_ = 0;
    bool audio_ = false;
    QString problem_;
    QString last_error_;
    int qr_size_ = 0;
    QString qr_modules_;
};

}  // namespace sonora::ui

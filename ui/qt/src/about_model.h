// SPDX-License-Identifier: GPL-3.0-or-later
//
// The About window's model (ADR-0343): this interface's own version from
// common/version beside what the engine process says it runs (about.get),
// so a half-finished update shows as two versions and a restart notice
// instead of being guessed. An engine without the "about" capability, or
// one that answers UnknownCommand, reads "unknown". No network here: the
// update check is another model (ADR-0344).
#pragma once

#include <QObject>
#include <QString>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "engine_adapter.h"

class QQuickItem;

namespace sonora::ui {

class ShellModel;

class AboutModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY openChanged)
    Q_PROPERTY(QString productName READ productName CONSTANT)
    Q_PROPERTY(QString uiVersion READ uiVersion CONSTANT)
    Q_PROPERTY(QString uiBuildId READ uiBuildId CONSTANT)
    Q_PROPERTY(QString uiCommitDate READ uiCommitDate CONSTANT)
    Q_PROPERTY(QString uiChannel READ uiChannel CONSTANT)
    Q_PROPERTY(QString license READ license CONSTANT)
    Q_PROPERTY(QString engineVersion READ engineVersion NOTIFY engineChanged)
    Q_PROPERTY(QString engineBuildId READ engineBuildId NOTIFY engineChanged)
    Q_PROPERTY(QString engineCommitDate READ engineCommitDate NOTIFY engineChanged)
    Q_PROPERTY(QString engineChannel READ engineChannel NOTIFY engineChanged)
    Q_PROPERTY(QString engineProtocol READ engineProtocol NOTIFY engineChanged)
    Q_PROPERTY(QString imageBuildId READ imageBuildId NOTIFY engineChanged)
    Q_PROPERTY(bool versionsDiffer READ versionsDiffer NOTIFY engineChanged)
    Q_PROPERTY(QString licenseText READ licenseText CONSTANT)
    Q_PROPERTY(QString credits READ credits CONSTANT)
    Q_PROPERTY(QString copyText READ copyText NOTIFY engineChanged)

public:
    // What the model needs of the engine link, injected so a test drives it
    // without a socket.
    struct Link {
        // Whether an engine is attached now, and its Hello's capabilities.
        std::function<bool()> connected;
        std::function<std::vector<std::string>()> capabilities;
        // Sends about.get; returns its seq, 0 when it could not be sent.
        std::function<uint64_t()> send_about;
    };

    explicit AboutModel(Link link, QObject* parent = nullptr);
    // Without an engine link (QML creates it so the About item never
    // disappears): the interface's own facts, the engine reading "unknown".
    explicit AboutModel(QObject* parent = nullptr) : AboutModel(Link{}, parent) {}

    bool open() const { return open_; }
    // Opening asks the engine again: a restarted engine may be another build.
    void setOpen(bool on);
    Q_INVOKABLE void toggleOpen() { setOpen(!open_); }

    QString productName() const;
    QString uiVersion() const;
    QString uiBuildId() const;
    QString uiCommitDate() const;
    QString uiChannel() const;
    QString license() const;
    QString engineVersion() const { return engine_version_; }
    QString engineBuildId() const { return engine_build_id_; }
    QString engineCommitDate() const { return engine_commit_date_; }
    QString engineChannel() const { return engine_channel_; }
    QString engineProtocol() const { return engine_protocol_; }
    QString imageBuildId() const { return image_build_id_; }
    // Known and not this interface's version or build: restart Sonora.
    bool versionsDiffer() const;
    QString licenseText() const;
    QString credits() const;
    // The lines a bug report wants, for "Copy information".
    QString copyText() const;
    Q_INVOKABLE void copyToClipboard() const;

    // Asks the engine (or settles on "unknown" without the capability).
    void refresh();
    // The engine's reply to about.get, on the interface thread.
    void onReply(const CommandOutcome& r);

    // How a channel word reads to the operator.
    static QString channelText(const QString& word);

signals:
    void openChanged();
    void engineChanged();

private:
    void setUnknown(const QString& protocol);

    Link link_;
    bool open_ = false;
    uint64_t pending_ = 0;
    QString engine_version_, engine_build_id_, engine_commit_date_, engine_channel_,
        engine_protocol_, image_build_id_;
};

// The model wired to the shell's engine link and reply stream, set as the
// root item's aboutModel; the hook goes when the returned model does.
class AboutHost {
public:
    AboutHost(QQuickItem* root, ShellModel& shell);
    ~AboutHost();
    AboutHost(const AboutHost&) = delete;
    AboutHost& operator=(const AboutHost&) = delete;
    AboutModel& model() { return *model_; }

private:
    ShellModel& shell_;
    std::unique_ptr<AboutModel> model_;
};

}  // namespace sonora::ui

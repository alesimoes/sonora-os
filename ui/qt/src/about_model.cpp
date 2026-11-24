// SPDX-License-Identifier: GPL-3.0-or-later
#include "about_model.h"

#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QQuickItem>
#include <QSysInfo>
#include <algorithm>

#include "shell_model.h"
#include "sonora/api/about.h"
#include "sonora/api/messages.h"
#include "sonora/version.h"

namespace sonora::ui {

namespace {

const QString kUnknown = QStringLiteral("unknown");

QString resource_text(const char* path) {
    QFile f(QString::fromLatin1(path));
    if (!f.open(QIODevice::ReadOnly)) return QString();
    return QString::fromUtf8(f.readAll());
}

}  // namespace

AboutModel::AboutModel(Link link, QObject* parent) : QObject(parent), link_(std::move(link)) {
    setUnknown(kUnknown);
}

void AboutModel::setOpen(bool on) {
    if (on == open_) return;
    open_ = on;
    emit openChanged();
    if (open_) refresh();
}

QString AboutModel::productName() const { return QString::fromLatin1(version::kProductName); }
QString AboutModel::uiVersion() const { return QString::fromLatin1(version::version()); }
QString AboutModel::uiBuildId() const { return QString::fromLatin1(version::build_id()); }
QString AboutModel::uiCommitDate() const { return QString::fromLatin1(version::commit_date()); }
QString AboutModel::uiChannel() const { return channelText(QString::fromLatin1(version::channel())); }
QString AboutModel::license() const { return QString::fromLatin1(version::kLicenseSpdx); }

QString AboutModel::channelText(const QString& word) {
    if (word == QLatin1String(api::kChannelDeb)) return QStringLiteral("Ubuntu/Debian package");
    if (word == QLatin1String(api::kChannelWindows)) return QStringLiteral("Windows installer");
    if (word == QLatin1String(api::kChannelImage)) return QStringLiteral("Sonora system image");
    if (word == QLatin1String(api::kChannelDev)) return QStringLiteral("Development build");
    if (word == QLatin1String(api::kChannelTgz)) return QStringLiteral("Archive (.tar.gz)");
    return word.isEmpty() ? kUnknown : word;
}

bool AboutModel::versionsDiffer() const {
    if (engine_version_ == kUnknown) return false;
    return engine_version_ != uiVersion() || engine_build_id_ != uiBuildId();
}

QString AboutModel::licenseText() const {
    const QString text = resource_text(":/sonora/LICENSE");
    return text.isEmpty() ? QStringLiteral("GNU General Public License, version 3 or later.") : text;
}

QString AboutModel::credits() const { return resource_text(":/sonora/about/CREDITS.txt"); }

QString AboutModel::copyText() const {
    QString t;
    t += productName() + QLatin1Char('\n');
    t += QStringLiteral("Interface: ") + uiVersion() + QStringLiteral(" (") + uiBuildId() +
         QStringLiteral(", ") + uiCommitDate() + QStringLiteral(")\n");
    t += QStringLiteral("Engine: ") + engine_version_ + QStringLiteral(" (") + engine_build_id_ +
         QStringLiteral(", ") + engine_commit_date_ + QStringLiteral(")\n");
    t += QStringLiteral("Protocol: ") + engine_protocol_ + QLatin1Char('\n');
    t += QStringLiteral("Channel: ") + uiChannel() + QLatin1Char('\n');
    if (!image_build_id_.isEmpty()) t += QStringLiteral("Image: ") + image_build_id_ + QLatin1Char('\n');
    t += QStringLiteral("System: ") + QSysInfo::prettyProductName() + QLatin1Char('\n');
    return t;
}

void AboutModel::copyToClipboard() const {
    if (QClipboard* clip = QGuiApplication::clipboard()) clip->setText(copyText());
}

void AboutModel::setUnknown(const QString& protocol) {
    engine_version_ = kUnknown;
    engine_build_id_ = kUnknown;
    engine_commit_date_ = kUnknown;
    engine_channel_ = kUnknown;
    engine_protocol_ = protocol;
    image_build_id_.clear();
    emit engineChanged();
}

void AboutModel::refresh() {
    pending_ = 0;
    if (!link_.connected || !link_.connected()) {
        setUnknown(kUnknown);
        return;
    }
    // Hello refuses any other protocol, so an attached engine speaks ours.
    const QString protocol = QString::number(api::kProtocolVersion);
    const std::vector<std::string> caps = link_.capabilities ? link_.capabilities()
                                                             : std::vector<std::string>{};
    if (std::find(caps.begin(), caps.end(), api::kCapabilityAbout) == caps.end()) {
        setUnknown(protocol);
        return;
    }
    setUnknown(protocol);
    pending_ = link_.send_about ? link_.send_about() : 0;
}

void AboutModel::onReply(const CommandOutcome& r) {
    if (pending_ == 0 || r.seq != pending_) return;
    pending_ = 0;
    api::AboutInfo info;
    std::string why;
    if (r.result != DispatchResult::Ok || !api::decode_about_info(r.message, info, why)) {
        // UnknownCommand included: an engine before about.get.
        setUnknown(engine_protocol_);
        return;
    }
    engine_version_ = QString::fromStdString(info.version);
    engine_build_id_ = QString::fromStdString(info.build_id);
    engine_commit_date_ = QString::fromStdString(info.commit_date);
    engine_channel_ = channelText(QString::fromStdString(info.channel));
    engine_protocol_ = QString::number(info.protocol);
    image_build_id_ = QString::fromStdString(info.image_build_id);
    emit engineChanged();
}

AboutHost::AboutHost(QQuickItem* root, ShellModel& shell) : shell_(shell) {
    AboutModel::Link link;
    // The link state the shell keeps from the adapter, not the command list:
    // an engine with no implemented commands (a fake) is still attached.
    link.connected = [&shell] { return shell.engineAlive(); };
    link.capabilities = [&shell] { return shell.engineAdapter().info().capabilities; };
    link.send_about = [&shell] { return shell.engineAdapter().send(api::kCommandAboutGet, CommandContext{}); };
    model_ = std::make_unique<AboutModel>(std::move(link));
    AboutModel* model = model_.get();
    shell_.setReplyHook(api::kCommandAboutGet, [model](const CommandOutcome& r) { model->onReply(r); });
    if (root != nullptr) root->setProperty("aboutModel", QVariant::fromValue(static_cast<QObject*>(model)));
}

AboutHost::~AboutHost() { shell_.clearReplyHook(api::kCommandAboutGet); }

}  // namespace sonora::ui

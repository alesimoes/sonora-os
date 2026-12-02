// SPDX-License-Identifier: GPL-3.0-or-later
#include "click_strip_model.h"

#include <algorithm>
#include <string>
#include <utility>

#include <QVariantMap>

#include "fader_taper.h"
#include "sonora/model/click_strip_edit.h"

namespace sonora::ui {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QString output_argument(int first, int width) {
    return width == 1 ? QString::number(first) + QStringLiteral(" mono") : QString::number(first);
}

// The strip's fader travel is the taper's, cut at the click's own top.
float top_position() { return fader_position_from_db(model::kClickMaxGainDb); }

}  // namespace

ClickModel::ClickModel(Hooks hooks, QObject* parent) : QObject(parent), hooks_(std::move(hooks)) {}

const model::ClickBus& ClickModel::click() const {
    static const model::ClickBus none;
    return hooks_.settings ? hooks_.settings() : none;
}

bool ClickModel::available() const {
    return hooks_.send && hooks_.implemented &&
           hooks_.implemented(QString::fromLatin1(model::kClickSetLevel)) &&
           hooks_.implemented(QString::fromLatin1(model::kClickToggleMute)) &&
           hooks_.implemented(QString::fromLatin1(model::kClickSetOutput));
}

double ClickModel::gainDb() const {
    const float db = riding_ ? ride_db_ : click().gain_db;
    return db <= model::kClickSilentDb ? model::kClickSilentDb : db;
}

QString ClickModel::gainText() const { return q(gain_text(static_cast<float>(gainDb()))); }

qreal ClickModel::position(qreal db) const {
    return std::clamp(fader_position_from_db(static_cast<float>(db)) / top_position(), 0.0f, 1.0f);
}

QString ClickModel::outputLabel() const {
    const model::ClickBus& c = click();
    if (c.hardware == model::kClickOnMaster) return QStringLiteral("Master");
    const QString label = QStringLiteral("Out ") + q(path_numbers(c.hardware, c.hardware_width));
    return outputMissing() ? label + QStringLiteral(" (missing)") : label;
}

bool ClickModel::outputMissing() const {
    const model::ClickBus& c = click();
    return c.hardware != model::kClickOnMaster && hooks_.device &&
           path_missing(hooks_.device(), c.hardware, c.hardware_width);
}

QString ClickModel::outputNotice() const {
    return outputMissing()
        ? QStringLiteral("this output is not on the connected device; the click plays nowhere")
        : QString();
}

QVariantList ClickModel::choices() const {
    const model::ClickBus& c = click();
    QVariantList out;
    QVariantMap master;
    master.insert(QStringLiteral("label"), QStringLiteral("Master"));
    master.insert(QStringLiteral("argument"), QStringLiteral("master"));
    master.insert(QStringLiteral("current"), c.hardware == model::kClickOnMaster);
    master.insert(QStringLiteral("section"), QStringLiteral("main"));
    out.append(master);
    const DeviceOutputs dev = hooks_.device ? hooks_.device() : DeviceOutputs{};
    for (const HardwareEntry& e : hardware_entries(dev)) {
        QVariantMap m;
        m.insert(QStringLiteral("label"), q(e.label));
        m.insert(QStringLiteral("argument"), output_argument(e.first, e.width));
        m.insert(QStringLiteral("current"), c.hardware == e.first && c.hardware_width == e.width);
        m.insert(QStringLiteral("section"), QStringLiteral("output"));
        out.append(m);
    }
    return out;
}

void ClickModel::refresh() { emit changed(); }

void ClickModel::refuse(const QString& why) const {
    if (hooks_.refuse) hooks_.refuse(why);
}

bool ClickModel::send(const char* command, const QString& argument) {
    const QString id = QString::fromLatin1(command);
    if (!hooks_.send || !hooks_.implemented || !hooks_.implemented(id)) {
        refuse(QStringLiteral("this engine has no click strip (") + id + QStringLiteral("); nothing was changed"));
        return false;
    }
    return hooks_.send(id, argument);
}

bool ClickModel::sendLevel(float db) {
    const QString arg = db <= model::kClickSilentDb ? QStringLiteral("-inf")
                                                    : QString::number(db, 'f', 2);
    return send(model::kClickSetLevel, arg);
}

void ClickModel::beginRide() {
    riding_ = true;
    ride_db_ = click().gain_db;
}

void ClickModel::faderDrag(qreal dy, qreal travel, bool fine) {
    if (travel <= 0) return;
    const float from = riding_ ? ride_db_ : click().gain_db;
    const float top = top_position();
    const float step = static_cast<float>(dy / travel) * (fine ? 0.1f : 1.0f);
    const float pos = std::clamp(fader_position_from_db(from) / top - step, 0.0f, 1.0f);
    // The ends are exact: the top is +6 dB and the bottom is -inf, whatever
    // the taper's rounding says between them.
    const float db = pos <= 0.0f   ? model::kClickSilentDb
                     : pos >= 1.0f ? model::kClickMaxGainDb
                                   : fader_db_from_position(pos * top);
    if (db == from) return;
    ride_db_ = db;
    emit changed();
    sendLevel(db);
}

void ClickModel::endRide() {
    riding_ = false;
    emit changed();
}

bool ClickModel::setLevelText(const QString& text) {
    float db = 0.0f;
    std::string why;
    if (!parse_gain_text(text.toStdString(), db, why)) {
        refuse(q(why));
        return false;
    }
    if (db > model::kClickMaxGainDb) {
        refuse(QStringLiteral("the click's level goes from -inf to +6 dB; \"") + text.trimmed() +
               QStringLiteral("\" is above it. Nothing was changed."));
        return false;
    }
    return sendLevel(db);
}

void ClickModel::resetLevel() { sendLevel(0.0f); }

void ClickModel::toggleMute() { send(model::kClickToggleMute, QString()); }

void ClickModel::openChooser() {
    if (chooser_open_) return;
    chooser_open_ = true;
    emit chooserChanged();
}

void ClickModel::closeChooser() {
    if (!chooser_open_) return;
    chooser_open_ = false;
    emit chooserChanged();
}

bool ClickModel::chooseItem(int index) {
    const QVariantList list = choices();
    if (index < 0 || index >= list.size()) return false;
    const QString arg = list[index].toMap().value(QStringLiteral("argument")).toString();
    closeChooser();
    return send(model::kClickSetOutput, arg);
}

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone_share_model.h"

#include <QTimer>
#include <utility>

#include "qr_code.h"

namespace sonora::ui {

namespace {

constexpr int kKillAfterMs = 2000;

}  // namespace

PhoneShareModel::PhoneShareModel(Config config, std::unique_ptr<PhoneProcess> process, Later later,
                                 QObject* parent)
    : QObject(parent), config_(std::move(config)), process_(std::move(process)), later_(std::move(later)) {
    if (!later_) {
        later_ = [this](int ms, std::function<void()> run) { QTimer::singleShot(ms, this, std::move(run)); };
    }
    process_->on_line = [this](const QString& line) { onLine(line); };
    process_->on_exit = [this](int code) { onExit(code); };
}

PhoneShareModel::~PhoneShareModel() {
    // The helper ends at EOF on its stdin anyway; the kill is for one stuck.
    process_->on_line = nullptr;
    process_->on_exit = nullptr;
    if (process_->running()) {
        process_->close_input();
        process_->kill();
    }
}

void PhoneShareModel::setOpen(bool open) {
    if (open_ == open) return;
    open_ = open;
    emit openChanged();
}

void PhoneShareModel::clearRun() {
    url_.clear();
    listeners_ = 0;
    audio_ = false;
    qr_size_ = 0;
    qr_modules_.clear();
}

void PhoneShareModel::setOn(bool on) {
    if (on == on_) return;
    if (!on) {
        on_ = false;
        stopping_ = true;
        clearRun();
        process_->close_input();
        const unsigned run = run_;
        later_(kKillAfterMs, [this, run]() {
            if (run == run_ && process_->running()) process_->kill();
        });
        emit stateChanged();
        return;
    }
    if (!config_.available) {
        problem_ = QStringLiteral("The listening helper (sonora-phone) is not installed.");
        emit stateChanged();
        return;
    }
    if (process_->running()) {
        problem_ = QStringLiteral("Still switching off. Try again in a moment.");
        emit stateChanged();
        return;
    }
    ++run_;
    on_ = true;
    stopping_ = false;
    problem_.clear();
    last_error_.clear();
    clearRun();
    emit stateChanged();
    QStringList args;
    if (!config_.endpoint.isEmpty()) args << QStringLiteral("--control-socket") << config_.endpoint;
    process_->start(config_.program, args);
}

void PhoneShareModel::newAddress() {
    if (!on_ || !ready()) return;
    process_->write_line(QStringLiteral("NEW-ADDRESS"));
}

void PhoneShareModel::onLine(const QString& line) {
    if (line.startsWith(QStringLiteral("READY url="))) {
        url_ = line.mid(10).trimmed();
        QrCode code;
        if (qr_encode(url_.toStdString(), code)) {
            qr_size_ = code.size;
            qr_modules_.clear();
            qr_modules_.reserve(code.size * code.size);
            for (bool d : code.dark) qr_modules_.append(d ? QLatin1Char('1') : QLatin1Char('0'));
        }
    } else if (line.startsWith(QStringLiteral("LISTENERS "))) {
        listeners_ = line.mid(10).trimmed().toInt();
    } else if (line.startsWith(QStringLiteral("AUDIO "))) {
        audio_ = line.mid(6).trimmed() == QStringLiteral("ok");
    } else if (line.startsWith(QStringLiteral("ERROR "))) {
        last_error_ = line.mid(6).trimmed();
        problem_ = last_error_;
    } else {
        return;
    }
    emit stateChanged();
}

void PhoneShareModel::onExit(int code) {
    if (stopping_) {
        stopping_ = false;
        return;
    }
    if (!on_) return;
    // Not asked for: off, with the helper's own words when it gave any. No
    // automatic restart (ADR-0361 section 4).
    on_ = false;
    clearRun();
    problem_ = !last_error_.isEmpty()
                   ? last_error_
                   : QStringLiteral("The listening helper stopped (exit code %1). Switch it on again to retry.")
                         .arg(code);
    emit stateChanged();
}

}  // namespace sonora::ui

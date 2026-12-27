// SPDX-License-Identifier: GPL-3.0-or-later
#include "shell_model.h"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QVariantMap>
#include <QQuickWindow>
#include <algorithm>
#include <chrono>
#include <set>
#include <string>
#include <utility>

#include "bounce_request.h"
#include "group_modifier.h"
#include "sonora/api/bounce.h"
#include "sonora/api/render.h"
#include "sonora/api/varispeed.h"

#include "meter_item.h"
#include "meter_model.h"
#include "qt_keys.h"
#include "text_focus.h"

namespace sonora::ui {

namespace {

// The transport text and track flags change at human rates. Re-reading them
// every fourth tick (15 Hz) costs a quarter of the text layout and still
// moves the clock faster than anyone reads it.
constexpr unsigned kStateEvery = 4;

QString clock_text(uint64_t frames, uint32_t rate) {
    if (rate == 0) return QStringLiteral("--:--:--.---");
    const uint64_t ms = frames * 1000 / rate;
    return QString::asprintf("%02llu:%02llu:%02llu.%03llu",
                             static_cast<unsigned long long>(ms / 3'600'000),
                             static_cast<unsigned long long>(ms / 60'000 % 60),
                             static_cast<unsigned long long>(ms / 1000 % 60),
                             static_cast<unsigned long long>(ms % 1000));
}

}  // namespace

ShellModel::ShellModel(EngineAdapter& engine, KeyRouter& router, QObject* parent)
    : QObject(parent), engine_(engine), router_(router), now_ns_([] {
          return static_cast<uint64_t>(
              std::chrono::duration_cast<std::chrono::nanoseconds>(
                  std::chrono::steady_clock::now().time_since_epoch())
                  .count());
      }) {
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, &ShellModel::tick);
    clock_.start();
    sized_rate_ = engine_.info().sample_rate;
    sized_buffer_ = engine_.info().buffer_frames;
    sized_tracks_ = engine_.info().track_count;
    for (uint32_t i = 0; i < sized_tracks_; ++i) armed_.push_back(false);
    feed_.resize(sized_tracks_);
    replies_.reserve(16);
    events_.reserve(16);
    xkb_scan_codes_ = qt_scan_codes_are_xkb(QGuiApplication::platformName());
    seen_focus_ = router_.commandsFocus();
    router_.setEngineCapabilities(engine_.info().capabilities);
}

void ShellModel::start(int hz) {
    setMeterHz(hz);
    refreshState();
    timer_.start();
}

void ShellModel::setMeterHz(int hz) {
    hz_ = std::clamp(hz, 1, 120);
    // Whole milliseconds: 60 Hz runs at 16 ms, i.e. 62.5 Hz. Close enough for
    // a display, and a precise timer cannot do fractions anyway.
    timer_.setInterval(std::max(1, 1000 / hz_));
    emit renderPathChanged();
}

QString ShellModel::formatText() const {
    const auto& i = engine_.info();
    return QStringLiteral("%1 Hz / %2 frames").arg(i.sample_rate).arg(i.buffer_frames);
}

QString ShellModel::profileName() const {
    return QString::fromStdString(router_.map().name());
}

bool ShellModel::cycleMode() const {
    const auto& b = router_.map().bindings();
    return std::any_of(b.begin(), b.end(),
                       [](const Binding& x) { return x.command == "transport.toggle_cycle"; });
}

QString ShellModel::keyFor(const QString& command) const {
    const std::string name = command.toStdString();
    for (const auto& b : router_.map().bindings()) {
        if (b.command == name) return QString::fromStdString(b.spec);
    }
    return QString();
}

QString ShellModel::recordCommand() const {
    const auto& b = router_.map().bindings();
    const bool ready = std::any_of(b.begin(), b.end(), [](const Binding& x) {
        return x.command == "transport.record_ready";
    });
    return ready ? QStringLiteral("transport.record_ready") : QStringLiteral("transport.record");
}

QStringList ShellModel::helpEntries() const {
    QStringList out;
    for (const auto& h : router_.help()) out << QString::fromStdString(h);
    return out;
}

void ShellModel::showRecoveryOffer(const QString& text, int count) {
    recovery_offer_ = text.isEmpty() ? QStringList() : text.split(QLatin1Char('\n'));
    recovery_count_ = text.isEmpty() ? 0 : count;
    recovery_refusal_.clear();
    emit recoveryChanged();
}

void ShellModel::addNotice(const QString& n) {
    // The engine says an autosave's caution again every period while its
    // cause lasts; the panel holds that text once. Other notices are events:
    // a second refusal is a second thing that happened, and is kept.
    if (n.startsWith(QStringLiteral("Autosave")) && notices_.contains(n)) return;
    notices_ << n;
    held_now_ = n;
    emit noticesChanged();
}

void ShellModel::dismissNotice(int index) {
    if (index < 0 || index >= notices_.size()) return;
    const QString gone = notices_.takeAt(index);
    // A dismissed notice must not come back when the same state is set again.
    if (gone == open_notice_) open_notice_.clear();
    if (gone == bounce_notice_) bounce_notice_.clear();
    emit noticesChanged();
}

void ShellModel::setOpenNotice(const QString& n) {
    if (n == open_notice_) return;
    if (!open_notice_.isEmpty()) notices_.removeOne(open_notice_);
    open_notice_ = n;
    if (!n.isEmpty()) notices_ << n;
    emit noticesChanged();
}

void ShellModel::setKeymapNotices(const QStringList& profile, const QStringList& essentials) {
    for (const QString& old : keymap_notices_) notices_.removeOne(old);
    profile_notices_ = profile;
    essentials_notices_ = essentials;
    keymap_notices_ = profile + essentials;
    notices_ << keymap_notices_;
    emit noticesChanged();
}

void ShellModel::followEngineCommands() {
    const std::vector<std::string> notices =
        router_.setEngineCommands(engine_.info().implemented_commands);
    QStringList lines;
    for (const auto& n : notices) lines << QString::fromStdString(n);
    if (lines != essentials_notices_) setKeymapNotices(profile_notices_, lines);
    seen_focus_ = router_.commandsFocus();
    emit keymapChanged();
}

void ShellModel::followEngineFormat() {
    const EngineInfo& i = engine_.info();
    sized_rate_ = i.sample_rate;
    sized_buffer_ = i.buffer_frames;
    sized_tracks_ = i.track_count;
    // A meter on a channel past the old count would otherwise read nothing,
    // which looks exactly like silence.
    feed_.resize(sized_tracks_);
    emit engineFormatChanged();
}

void ShellModel::setProfiles(std::vector<ProfileEntry> entries, std::string current,
                             Remember remember) {
    profiles_ = std::move(entries);
    // Compared with each entry's file, which list_profiles normalised.
    profile_file_ = profile_path(current);
    remember_ = std::move(remember);
    emit keymapChanged();
}

QVariantList ShellModel::profiles() const {
    QVariantList out;
    for (const ProfileEntry& e : profiles_) {
        QVariantMap m;
        m.insert(QStringLiteral("name"), QString::fromStdString(e.name));
        m.insert(QStringLiteral("file"), QString::fromStdString(e.file));
        m.insert(QStringLiteral("error"), QString::fromStdString(e.error));
        m.insert(QStringLiteral("current"), e.file == profile_file_);
        out << m;
    }
    return out;
}

void ShellModel::useProfile(const QString& qfile) {
    const std::string file = profile_path(qfile.toStdString());
    // Loaded again, not taken from the list: the file may have changed
    // since the list was made, and what runs must be what was checked.
    KeyMap map;
    std::string err;
    if (file.empty()) {
        map = KeyMap::built_in_default();
    } else if (!KeyMap::load_file(file, map, err)) {
        for (ProfileEntry& e : profiles_) {
            if (e.file == file) e.error = err;
        }
        emit keymapChanged();
        say(QStringLiteral("key map refused, keys unchanged: ") + QString::fromStdString(err));
        return;
    }
    const std::vector<std::string> notices = router_.setMap(std::move(map));
    profile_file_ = file;
    for (ProfileEntry& e : profiles_) {
        if (e.file == file) e.error.clear();
    }
    QStringList essentials;
    for (const auto& n : notices) essentials << QString::fromStdString(n);
    QStringList lines;
    std::string why;
    if (remember_ && !remember_(file, why)) {
        lines << QStringLiteral("this key map is used until the interface restarts, and "
                                "then the previous one again: ") +
                     QString::fromStdString(why);
    }
    setKeymapNotices(lines, essentials);
    seen_focus_ = router_.commandsFocus();
    emit keymapChanged();
    say(QStringLiteral("Keys: ") + profileName());
}

void ShellModel::setCaptureMode(bool on) {
    capture_mode_ = on;
    emit renderPathChanged();
}

void ShellModel::setRenderPath(const QString& text, bool software, bool meters_available) {
    render_path_ = text;
    software_ = software;
    meters_available_ = meters_available;
    emit renderPathChanged();
}

void ShellModel::attachMeter(MeterItem* m) {
    if (std::find(meters_.begin(), meters_.end(), m) == meters_.end()) meters_.push_back(m);
}

void ShellModel::detachMeter(MeterItem* m) {
    meters_.erase(std::remove(meters_.begin(), meters_.end(), m), meters_.end());
}

void ShellModel::feedMeter(MeterItem* m, bool alive, float dt) {
    if (!alive) {
        m->setNoData();
        return;
    }
    if (!m->isVisible()) return;
    float peak = 0.0f;
    bool ok = false;
    if (m->busSide() >= 0) {
        ok = feed_.bus(engine_, static_cast<std::size_t>(m->busSide()), peak);
    } else if (m->auxBus() >= 0) {
        // A return's meter is always after its fader, whatever the tracks'.
        ok = feed_.aux(engine_, static_cast<std::size_t>(m->auxBus()),
                       static_cast<std::size_t>(m->side() > 0 ? 1 : 0), peak);
    } else {
        const auto ch = static_cast<std::size_t>(m->channel());
        if (meter_point_ == MeterPoint::Pre) {
            ok = feed_.input(engine_, ch, peak);
        } else if (m->side() >= 0) {
            ok = feed_.post(engine_, ch, static_cast<std::size_t>(m->side()), peak);
        } else {
            ok = feed_.post_max(engine_, ch, peak);
        }
    }
    if (ok) m->feed(peak, dt);
}

void ShellModel::setMeterPoint(MeterPoint p) {
    if (p == meter_point_) return;
    meter_point_ = p;
    // The ballistics and the over latch belong to the point they were read
    // at: a clip before the fader says nothing about after it.
    for (MeterItem* m : meters_) {
        if (m->busSide() < 0 && m->auxBus() < 0) m->reset();
    }
    strip_peaks_.clearTracks();
}

void ShellModel::hideMeters() {
    for (MeterItem* m : meters_) m->setVisible(false);
}

void ShellModel::routeKeysFrom(QQuickWindow* window) { window->installEventFilter(this); }

bool ShellModel::eventFilter(QObject* watched, QEvent* event) {
    if (text_entry_ || typing_in(qobject_cast<QQuickWindow*>(watched))) {
        switch (event->type()) {
            case QEvent::ShortcutOverride:
            case QEvent::KeyPress:
            case QEvent::KeyRelease:
                return QObject::eventFilter(watched, event);
            default:
                break;
        }
    }
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
        const Qt::KeyboardModifiers m = static_cast<QKeyEvent*>(event)->modifiers();
        emit keyModifiersChanged(m.testFlag(Qt::ControlModifier), m.testFlag(Qt::AltModifier),
                                 m.testFlag(Qt::ShiftModifier));
    }
    switch (event->type()) {
        case QEvent::ShortcutOverride:
            // Claim every key before Qt's shortcut machinery or a focused
            // control can: there is one key system and it is the profile.
            event->accept();
            return true;
        case QEvent::KeyRelease:
            return true;
        case QEvent::KeyPress: {
            auto* k = static_cast<QKeyEvent*>(event);
            KeyChord chord;
            switch (chord_from_qt_key(qt_key_input(*k, xkb_scan_codes_), chord)) {
                case QtKeyDecode::Chord:
                    routeChord(chord);
                    break;
                case QtKeyDecode::Unrecognised:
                    say(QStringLiteral("that key means nothing here"));
                    break;
                case QtKeyDecode::ModifierOnly:
                case QtKeyDecode::AutoRepeat:
                    break;
            }
            return true;
        }
        default:
            return QObject::eventFilter(watched, event);
    }
}

void ShellModel::invoke(const QString& command, int target) {
    CommandContext ctx;
    ctx.target = target;
    report(router_.invoke(command.toStdString(), ctx));
}

void ShellModel::armClick(int track, int modifiers, const QList<int>& selected) {
    static const QString toggle = QStringLiteral("track.toggle_arm");
    // Ctrl+Shift: this track only, before Ctrl alone so it is not record safe.
    // The engine expands the group inside the command; "alone" skips that.
    if (overrideGroup(modifiers)) {
        invokeWith(toggle, track, QStringLiteral("alone"));
        return;
    }
    // Pro Tools' Command-click: Record Safe, as Ctrl-click on S is solo safe.
    if ((modifiers & Qt::ControlModifier) != 0) {
        invoke(QStringLiteral("track.toggle_record_safe"), track);
        return;
    }
    const bool alt = (modifiers & Qt::AltModifier) != 0;
    const bool shift = (modifiers & Qt::ShiftModifier) != 0;
    if (!alt && !shift) {
        invoke(toggle, track);
        return;
    }
    // The state the engine holds now, read at the click: the published list
    // is up to a refresh old, and a click on it would spread a state the
    // button no longer shows. Without a fresh read there is no "new state"
    // to spread; the plain toggle lets the router or the engine say why.
    std::vector<bool> now;
    if (engine_.engine_alive(now_ns_())) {
        engine_.frame(now_frame_);
        if (!now_frame_.transport.stale) {
            for (const auto& s : now_frame_.tracks) now.push_back(s.armed);
        }
    }
    const int n = static_cast<int>(now.size());
    if (track < 0 || track >= n) {
        invoke(toggle, track);
        return;
    }
    const bool on = !now[static_cast<std::size_t>(track)];
    if (!shift) {
        invoke(on ? QStringLiteral("track.arm_all") : QStringLiteral("track.disarm_all"), -1);
        return;
    }
    for (int t : selected) {
        if (t >= 0 && t < n && now[static_cast<std::size_t>(t)] != on) invoke(toggle, t);
    }
}

// What ends a refusal: the operator moved on (Stop, Play), or took the Record
// again. Keys reach the shell through report(), buttons through invoke(), and
// the engine's answer through tick(): all three apply this.
bool ShellModel::clearsRecordRefusal(const std::string& c) {
    return c == "transport.stop" || c == "transport.play" || c == "transport.toggle_play";
}

// The arm commands too: a refused arm (a record-safe track, ADR-0245) is why
// the next take will not record that track, so it is held with the rest.
bool ShellModel::isRecordCommand(const std::string& c) {
    return c == "transport.record_ready" || c == "transport.record" ||
           c == "transport.toggle_input_only" || c == "transport.toggle_pre_post_roll" ||
           c == "transport.toggle_quick_punch" || c == "track.toggle_arm" ||
           c == "track.arm_all" || c == "track.arm";
}

void ShellModel::holdRecordRefusal(const QString& why) {
    if (record_refusal_ == why) return;
    record_refusal_ = why;
    emit transportChanged();
}

bool ShellModel::invokeWith(const QString& command, int target, const QString& argument) {
    CommandContext ctx;
    ctx.target = target;
    ctx.argument = argument.toStdString();
    const RouteResult r = router_.invoke(command.toStdString(), ctx);
    report(r);
    // A Sent command has not run yet; only an interface command answers now.
    return r.kind == RouteResult::Kind::Local && r.result == DispatchResult::Ok;
}

QString ShellModel::latencyMs() const {
    const uint32_t rate = engine_.info().sample_rate;
    if (rate == 0) return QString();
    return QString::number(1000.0 * latency_frames_ / rate, 'f', 2) + QStringLiteral(" ms");
}

QString ShellModel::latencySource() const {
    switch (latency_source_) {
        case api::LatencySource::None: return QStringLiteral("not measured: takes are not moved");
        case api::LatencySource::Measured: return QStringLiteral("measured through a cable");
        case api::LatencySource::Manual: return QStringLiteral("set by hand");
        case api::LatencySource::Backend:
            return QStringLiteral("as the audio server reports it, without the converters' delay");
    }
    return QString();
}

bool ShellModel::latencyFailed() const {
    switch (latency_status_) {
        case api::LatencyStatus::NoSignal:
        case api::LatencyStatus::Unstable:
        case api::LatencyStatus::Discontinuity:
        case api::LatencyStatus::NoPort: return true;
        default: return false;
    }
}

void ShellModel::holdLatencyRefusal(const QString& why) {
    if (latency_refusal_ == why) return;
    latency_refusal_ = why;
    emit latencyChanged();
}

void ShellModel::holdConsolidate(const QString& text, bool failed, bool running) {
    if (text == consolidate_text_ && failed == consolidate_failed_ && running == consolidate_running_) {
        return;
    }
    consolidate_text_ = text;
    consolidate_failed_ = failed;
    consolidate_running_ = running;
    emit consolidateChanged();
}

void ShellModel::latencyCommand(const char* command, const QString& argument) {
    holdLatencyRefusal(QString());
    CommandContext ctx;
    ctx.argument = argument.toStdString();
    const RouteResult r = router_.invoke(command, ctx);
    report(r);
    // Refused before it left (not implemented, say): held as an engine's is.
    if (r.kind != RouteResult::Kind::Sent && !r.message.empty()) {
        holdLatencyRefusal(QString::fromStdString(r.message));
    }
}

void ShellModel::measureLatency(int output, int input) {
    latencyCommand("latency.measure", QString::number(output) + QLatin1Char(':') + QString::number(input));
}

void ShellModel::cancelLatency() { latencyCommand("latency.cancel", QString()); }

void ShellModel::setLatency(int frames) {
    latencyCommand("latency.set", QString::number(frames));
}

bool ShellModel::bounceAvailable() const {
    const auto& caps = engine_.info().capabilities;
    return std::find(caps.begin(), caps.end(), api::kCapabilityBounce) != caps.end();
}

void ShellModel::holdBounceRefusal(const QString& why) {
    if (bounce_refusal_ == why) return;
    bounce_refusal_ = why;
    emit bounceChanged();
}

// Held in the footer's notices like the recovery offer's: no 2.5 s status.
void ShellModel::setBounceNotice(const QString& text) {
    if (text == bounce_notice_) return;
    if (!bounce_notice_.isEmpty()) notices_.removeOne(bounce_notice_);
    bounce_notice_ = text;
    if (!text.isEmpty()) notices_ << text;
    emit noticesChanged();
}

void ShellModel::startBounce(bool real_time, const QString& file, int bits, int rate,
                             const QString& dither, bool normalise, qreal target_lufs,
                             const QString& name, int kbps, qlonglong start, qlonglong end,
                             qlonglong preroll) {
    holdBounceRefusal(QString());
    if (!bounceRunning()) bounce_is_stems_ = false;
    api::BounceOptions o = bounce_request(real_time, file, bits, rate, dither, kbps);
    o.normalise = normalise;
    o.target_lufs = static_cast<double>(target_lufs);
    o.name = name.trimmed().toStdString();
    apply_bounce_range(o, start, end, preroll, bounceRangeAvailable());
    if (!bounceRunning()) noteBounceStart(real_time, start, end, o.preroll > 0 ? preroll : 0);
    CommandContext ctx;
    ctx.argument = bounceArgument(o, real_time);
    const RouteResult r = router_.invoke("mix.bounce", ctx);
    report(r);
    // Refused before it left (not implemented, say): held as an engine's is.
    if (r.kind != RouteResult::Kind::Sent && !r.message.empty()) {
        holdBounceRefusal(QString::fromStdString(r.message));
    }
}

void ShellModel::cancelBounce() {
    holdBounceRefusal(QString());
    CommandContext ctx;
    report(router_.invoke("mix.bounce_cancel", ctx));
}

void ShellModel::dismissBounce() {
    setBounceNotice(QString());
    if (bounce_state_ != 0) bounce_outcome_ = BounceOutcome();
    bounce_open_note_.clear();
    bounce_copied_ = false;
    if (bounce_state_ != 0) {
        bounce_state_ = -1;
        bounce_progress_ = 0.0;
    }
    emit bounceChanged();
}

bool ShellModel::renderAvailable() const {
    const auto& caps = engine_.info().capabilities;
    return std::find(caps.begin(), caps.end(), api::kCapabilityRender) != caps.end();
}

bool ShellModel::renderInsertAvailable() const {
    const auto& caps = engine_.info().capabilities;
    return std::find(caps.begin(), caps.end(), api::kCapabilityRenderInsert) != caps.end();
}

bool ShellModel::stereoCombineAvailable() const {
    const auto& caps = engine_.info().capabilities;
    return std::find(caps.begin(), caps.end(), api::kCapabilityStereoCombine) != caps.end();
}

void ShellModel::holdRenderNotice(const QString& text) {
    if (text == render_notice_) return;
    render_notice_ = text;
    emit renderChanged();
}

void ShellModel::cancelRender() {
    CommandContext ctx;
    report(router_.invoke("track.render_cancel", ctx));
}

void ShellModel::dismissRender() {
    render_notice_.clear();
    if (render_state_ != 0) {
        render_state_ = -1;
        render_progress_ = 0.0;
    }
    emit renderChanged();
}

qreal ShellModel::scaleY(qreal db, qreal h) const {
    const float top = meter_over_band(static_cast<float>(h)) + 1.0f;
    const float span = static_cast<float>(h) - top;
    return top + span * (1.0f - dbfs_to_fraction(static_cast<float>(db)));
}

QList<qreal> ShellModel::scaleMarks() const {
    QList<qreal> out;
    for (float db : kScaleMarksDb) out << db;
    return out;
}

void ShellModel::report(const RouteResult& r) {
    if (r.kind == RouteResult::Kind::Sent && clearsRecordRefusal(r.command)) {
        holdRecordRefusal(QString());
    }
    // Refused before it left (not implemented, or by the window): held as
    // the engine's is, from a key as from a button, for every command that
    // starts or sets up a take (Space under the default profile included).
    if (is_take_command(r.command) && r.kind != RouteResult::Kind::Sent && !r.message.empty()) {
        holdRecordRefusal(QString::fromStdString(r.message));
    }
    if (router_.commandsFocus() != seen_focus_) {
        seen_focus_ = router_.commandsFocus();
        emit keymapChanged();
    }
    if (r.kind == RouteResult::Kind::Sent && r.command == api::kVarispeedCommand) {
        followVarispeed(r.ctx.argument);
    }
    // These hold their refusal as a notice; the same words on the status line
    // read as a second refusal. The others keep both: their dialogs read the
    // status line.
    static const std::set<std::string> kSaidOnce = {
        "edit.fades",         "edit.fade_selection", "edit.trim_to_selection",
        "edit.insert_silence", "clip.toggle_mute",    "clip.warp"};
    const QString held = std::exchange(held_now_, QString());
    const QString message = QString::fromStdString(r.message);
    if (kSaidOnce.count(r.command) != 0 && !held.isEmpty() && message.endsWith(held)) {
        say(QString());
    } else if (!r.message.empty()) {
        say(message);
    } else if (r.kind == RouteResult::Kind::Local) {
        say(QString());
    }
    // A Sent command reports when its reply arrives, in tick().
}

void ShellModel::followVarispeed(const std::string& argument) {
    double ratio = 1.0;
    std::string why;
    if (!api::parse_varispeed(argument, ratio, why) || ratio == varispeed_) return;
    varispeed_ = ratio;
    emit varispeedChanged();
}

void ShellModel::say(const QString& message) {
    status_until_ns_ = clock_.nsecsElapsed() + status_hold_ns_;
    if (!message.isEmpty()) emit said(message);
    if (status_ == message) return;
    status_ = message;
    emit statusChanged();
}

bool ShellModel::readTransport(TransportSnapshot& out) {
    if (!engine_.engine_alive(now_ns_())) return false;
    engine_.frame(now_frame_);
    if (now_frame_.transport.stale) return false;
    out = now_frame_.transport;
    return true;
}

void ShellModel::tick() {
    const int64_t t0 = clock_.nsecsElapsed();
    const float dt = last_tick_ns_ < 0 ? 0.0f
                                       : static_cast<float>(t0 - last_tick_ns_) * 1e-9f;
    if (stats_ && last_tick_ns_ >= 0 && stats_->interval_ns.size() < stats_->interval_ns.capacity()) {
        stats_->interval_ns.push_back(t0 - last_tick_ns_);
    }
    last_tick_ns_ = t0;

    replies_.clear();
    engine_.poll(replies_);
    // A handful of short strings, compared without allocating; they differ
    // only after a reconnect to an engine that is another build.
    if (engine_.info().implemented_commands != router_.engineCommands()) followEngineCommands();
    if (engine_.info().capabilities != router_.engineCapabilities()) {
        router_.setEngineCapabilities(engine_.info().capabilities);
        // The Track menu's render entries read the capabilities.
        emit renderChanged();
    }
    const EngineInfo& info = engine_.info();
    const bool reformatted = info.sample_rate != sized_rate_ ||
                             info.buffer_frames != sized_buffer_ ||
                             info.track_count != sized_tracks_;
    if (reformatted) followEngineFormat();
    for (const auto& r : replies_) {
        if (const auto hook = reply_hooks_.find(r.command); hook != reply_hooks_.end()) hook->second(r);
        const bool recovery =
            r.command == "session.place_recovered" || r.command == "session.leave_recovered";
        const bool latency = r.command.compare(0, 8, "latency.") == 0;
        if (r.result == DispatchResult::Ok) {
            if (isRecordCommand(r.command) || clearsRecordRefusal(r.command)) {
                holdRecordRefusal(QString());
            }
            if (!r.live && !status_.isEmpty()) say(QString());
            continue;
        }
        const std::string why = r.message.empty() ? dispatch_result_text(r.result) : r.message;
        if (isRecordCommand(r.command)) holdRecordRefusal(QString::fromStdString(why));
        // Held under the offer, not on the status line that clears.
        if (recovery && !recovery_offer_.isEmpty()) {
            recovery_refusal_ = QString::fromStdString(why);
            emit recoveryChanged();
        }
        if (latency) holdLatencyRefusal(QString::fromStdString(why));
        // The cheap refusals come back in the reply, before any render (a take
        // recording, a range the model refuses): held, the status line clears.
        if (r.command == "session.consolidate") {
            holdConsolidate(QString::fromStdString(why), true, false);
        }
        // A destructive edit the engine would not make (a take is recording, a
        // file will not read): held until dismissed, not on the status line
        // that clears, so the operator does not believe the samples changed.
        if (r.command == "sample.edit") {
            addNotice(QStringLiteral("Sample edit refused: ") + QString::fromStdString(why));
        }
        // A fold that would change audio is refused with its first cause; held
        // until dismissed so the operator does not believe the tracks changed.
        if (r.command == api::kCommandCombineStereo || r.command == api::kCommandSplitMono) {
            addNotice((r.command == api::kCommandCombineStereo ? QStringLiteral("Combine to Stereo refused: ")
                                                               : QStringLiteral("Split to Mono refused: ")) +
                      QString::fromStdString(why));
        }
        if ((r.command.compare(0, 10, "mix.bounce") == 0 || r.command == "mix.stems") &&
            !(bounce_owned_ && bounce_owned_(r.seq))) {
            holdBounceRefusal(QString::fromStdString(why));
        }
        // The refusal of a render stays in the footer, not on the 2.5 s line.
        if (r.command == "track.freeze" || r.command == "track.commit" ||
            r.command == "track.process_selection" || r.command == "track.unfreeze" ||
            r.command == "track.render_cancel") {
            holdRenderNotice(QStringLiteral("Render refused: ") + QString::fromStdString(why));
        }
        // These replies are wire text, not words: the unused-audio dialogs
        // read them and hold their own refusal (ADR-0358).
        if (r.command.rfind("session.unused.", 0) == 0 || r.command.rfind("session.trash.", 0) == 0) {
            continue;
        }
        say(QString::fromStdString(r.command + ": " + why));
    }
    takeEvents();
    if (engine_.take_catalog(catalog_) && plugin_sinks_.catalog) plugin_sinks_.catalog(catalog_);
    telemetry_.clear();
    if (engine_.take_telemetry(telemetry_) && plugin_sinks_.telemetry) {
        for (const api::PluginTelemetry& t : telemetry_) plugin_sinks_.telemetry(t);
    }

    const bool alive = engine_.engine_alive(now_ns_());
    // Read only while dead: a live engine's link has nothing to say, and the
    // reason changes as reconnection attempts fail.
    QString link_error = alive ? QString() : QString::fromStdString(engine_.link_error());
    // A sentence of its own on the banner.
    if (!link_error.isEmpty()) link_error[0] = link_error[0].toUpper();
    if (alive != alive_ || link_error != link_error_) {
        // The engine that comes back sends the offer that stands then, if
        // any; this one is the dead engine's.
        if (!alive && !recovery_offer_.isEmpty()) showRecoveryOffer(QString(), 0);
        alive_ = alive;
        link_error_ = link_error;
        emit engineAliveChanged();
    }
    feed_.begin_tick();
    for (MeterItem* m : meters_) feedMeter(m, alive, dt);
    if (alive) strip_peaks_.take(feed_, engine_, meter_point_);
    // One frame of the state block per tick at most, shared by the sink
    // and the refresh, so both draw the same publish.
    // A new format refreshes at once: the arm buttons and the clock are
    // sized and read from it.
    const bool refresh = ++tick_count_ % kStateEvery == 0 || reformatted;
    if (alive && (transport_sink_ || live_take_sink_ || refresh)) engine_.frame(frame_);
    if (transport_sink_) transport_sink_(alive ? frame_.transport : TransportSnapshot{}, alive);
    if (live_take_sink_) {
        // A stale read says nothing about the tracks; the next tick's peak,
        // the maximum since this reader's last, covers this one too.
        if (alive && !frame_.transport.stale &&
            frame_.transport.state == TransportMode::Recording) {
            const std::size_t n = std::min(feed_.tracks(), frame_.tracks.size());
            float unused = 0.0f;
            for (std::size_t ch = 0; ch < n; ++ch) {
                if (frame_.tracks[ch].armed) feed_.input(engine_, ch, unused);
            }
        }
        live_take_sink_(frame_, feed_.input_values(), alive);
    }
    if (refresh) refreshState(false);
    if (refresh && plugin_sinks_.frame) plugin_sinks_.frame(frame_, alive);
    if (refresh && loudness_sink_) loudness_sink_(frame_, alive);
    // An open key sequence keeps its text up: it has no timeout, so the
    // operator must be able to see it is open.
    if (!status_.isEmpty() && t0 > status_until_ns_ && !router_.sequencePending()) {
        status_.clear();
        emit statusChanged();
    }

    if (stats_ && stats_->tick_ns.size() < stats_->tick_ns.capacity()) {
        stats_->tick_ns.push_back(clock_.nsecsElapsed() - t0);
    }
}

void ShellModel::takeEvents() {
    events_.clear();
    engine_.take_events(events_);
    if (events_.empty()) return;
    for (const EngineEvent& e : events_) {
        const QString text = QString::fromStdString(e.text);
        switch (e.kind) {
            case EngineEventKind::Notice:
                addNotice(text);
                break;
            case EngineEventKind::InputsMissing:
                inputs_missing_ = text;
                break;
            case EngineEventKind::TakeFailed:
                take_failed_ = text;
                break;
            case EngineEventKind::Fatal:
                fatal_ = text.isEmpty() ? QStringLiteral("the audio backend failed") : text;
                break;
            case EngineEventKind::RecoveryOffer:
                showRecoveryOffer(text, static_cast<int>(e.take));
                break;
            case EngineEventKind::SessionFolder:
                setSessionRoot(text);
                emit sessionFolder(text, (e.flags & api::kFolderUntitled) != 0);
                break;
            case EngineEventKind::Latency:
                latency_known_ = true;
                latency_frames_ = static_cast<int>(e.take);
                latency_source_ = api::latency_source(e.flags);
                latency_status_ = api::latency_status(e.flags);
                latency_result_ = text;
                latency_outputs_ = static_cast<int>(e.insert);
                emit latencyChanged();
                break;
            case EngineEventKind::Consolidate:
                switch (e.flags) {
                    case api::kConsolidateRunning:
                        holdConsolidate(QStringLiteral("Consolidating… %1 %")
                                            .arg(static_cast<int>(e.take / 10)),
                                        false, true);
                        break;
                    case api::kConsolidateFailed:
                        holdConsolidate(QStringLiteral("Consolidate failed: ") + text, true, false);
                        break;
                    default:   // Done: the region is in the document; Cancelled: nothing changed
                        holdConsolidate(QString(), false, false);
                        break;
                }
                break;
            case EngineEventKind::Bounce: {
                const auto state = static_cast<api::BounceState>(e.flags);
                bounce_state_ = static_cast<int>(e.flags);
                const bool wrote = state == api::BounceState::Done ||
                                   state == api::BounceState::FinishedWithDropouts;
                bounce_progress_ = state == api::BounceState::Running
                                       ? std::min<qreal>(1.0, static_cast<qreal>(e.take) / 1000.0)
                                       : (wrote ? 1.0 : 0.0);
                noteBounceProgress(state == api::BounceState::Running);
                bounce_outcome_ = BounceOutcome::from_event(state, e.text, bounce_is_stems_, e.insert,
                                                            engine_.info().sample_rate);
                bounce_open_note_.clear();
                bounce_copied_ = false;
                // One notice stands at a time: the last bounce's is replaced
                // by the next one's and held until put away.
                setBounceNotice(bounce_outcome_.notice());
                emit bounceChanged();
                break;
            }
            case EngineEventKind::Render: {
                const auto state = static_cast<api::RenderState>(e.flags);
                // A refusal stands through the progress of the render that
                // was already under way; a new render clears it.
                const bool begins = state == api::RenderState::Running && render_state_ != 0;
                render_state_ = static_cast<int>(e.flags);
                render_progress_ = state == api::RenderState::Running
                                       ? std::min<qreal>(1.0, static_cast<qreal>(e.take) / 1000.0)
                                       : (state == api::RenderState::Done ? 1.0 : 0.0);
                // One notice stands at a time, replaced by the next render's
                // and held until put away.
                switch (state) {
                    case api::RenderState::Running:
                        if (begins) render_notice_.clear();
                        break;
                    case api::RenderState::Done: render_notice_ = text; break;
                    case api::RenderState::Failed:
                        render_notice_ = QStringLiteral("Render failed: ") + text;
                        break;
                    case api::RenderState::Cancelled:
                        render_notice_ = QStringLiteral("Render stopped: ") + text;
                        break;
                }
                emit renderChanged();
                break;
            }
            case EngineEventKind::LoopPreviewEnded:
                emit loopPreviewEnded(e.flags, text);
                break;
            case EngineEventKind::PluginEditor:
                if (plugin_sinks_.editor) plugin_sinks_.editor(e);
                break;
            // The Sync window's, through ControlAdapter's LTC sink.
            case EngineEventKind::LtcSync: break;
            case EngineEventKind::PluginFault:
                if (plugin_sinks_.fault) {
                    plugin_sinks_.fault(e.insert, e.text);
                } else if (!e.text.empty()) {
                    // No slot to show it on: a notice, so it is not lost.
                    addNotice(text);
                }
                break;
        }
    }
    // Most urgent first: a backend that stopped ends the session, a failed
    // take is losing audio now, missing inputs record silence.
    QStringList parts;
    if (!fatal_.isEmpty()) parts << fatal_;
    if (!take_failed_.isEmpty()) parts << take_failed_;
    if (!inputs_missing_.isEmpty()) parts << QStringLiteral("no inputs: ") + inputs_missing_;
    const QString alert = parts.join(QStringLiteral(" · "));
    if (alert != alert_text_) {
        alert_text_ = alert;
        emit alertChanged();
    }
}

void ShellModel::refreshState(bool read_frame) {
    bool changed = false;
    const auto set = [&changed](auto& field, const auto& value) {
        if (field != value) {
            field = value;
            changed = true;
        }
    };

    if (!alive_) {
        // Not the last values: a dead engine's last clock and take number
        // look exactly like a live one that is stopped.
        set(transport_text_, QStringLiteral("NO ENGINE"));
        set(recording_, false);
        set(record_ready_, false);
        set(monitor_mute_, false);
        set(monitor_mono_, false);
        set(low_latency_, false);
        set(clock_text_, QStringLiteral("--:--:--.---"));
        set(stale_, false);
        set(health_text_, QStringLiteral("engine not responding: meters show no data"));
        if (changed) emit transportChanged();
        return;
    }

    if (read_frame) engine_.frame(frame_);
    const TransportSnapshot& t = frame_.transport;
    set(stale_, t.stale);
    if (!t.stale) {
        set(monitor_mute_, t.monitor_mute);
        set(monitor_mono_, t.monitor_mono);
        set(low_latency_, t.low_latency);
        const QString mode = t.state == TransportMode::Recording ? QStringLiteral("REC")
                             : t.state == TransportMode::Rolling ? QStringLiteral("PLAY")
                             : t.record_ready                    ? QStringLiteral("READY")
                                                                 : QStringLiteral("STOP");
        set(transport_text_, mode);
        const bool was_recording = recording_;
        set(recording_, t.state == TransportMode::Recording);
        set(record_ready_, t.record_ready && t.state != TransportMode::Recording);
        // A take that started answers a refusal made before it.
        // Only on the transition: a switch refused during the take stays held.
        if (t.state == TransportMode::Recording && !was_recording) holdRecordRefusal(QString());
        set(clock_text_, clock_text(t.playhead_frames, engine_.info().sample_rate));
        set(take_, static_cast<int>(t.take));
        set(xruns_, static_cast<int>(t.xruns));
        QStringList health;
        if (t.health_flags & kHealthServerGone) health << QStringLiteral("audio server gone");
        if (t.health_flags & kHealthNoInputs) health << QStringLiteral("no inputs connected");
        if (t.health_flags & kHealthTakeFailed) health << QStringLiteral("take failed");
        if (t.health_flags & kHealthPluginsDisabled) health << QStringLiteral("plugins disabled");
        set(health_text_, health.join(QStringLiteral(" · ")));
    }

    QList<bool> armed, stereo_out;
    int overruns = 0;
    for (uint32_t i = 0; i < engine_.info().track_count; ++i) {
        const TrackSnapshot s = i < frame_.tracks.size() ? frame_.tracks[i] : TrackSnapshot{};
        armed << s.armed;
        stereo_out << s.stereo_out;
        overruns += static_cast<int>(s.overruns);
    }
    set(overruns_, overruns);
    if (changed) emit transportChanged();
    if (armed != armed_ || stereo_out != stereo_out_) {
        armed_ = armed;
        stereo_out_ = stereo_out;
        emit tracksChanged();
    }
}

}  // namespace sonora::ui

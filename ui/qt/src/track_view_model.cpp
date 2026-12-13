// SPDX-License-Identifier: GPL-3.0-or-later
#include "track_view_model.h"

#include <QVariantMap>
#include <algorithm>

#include "track_selection_targets.h"

namespace sonora::ui {

namespace {

constexpr const char* kPresets = "mini, small, medium, large, jumbo or extreme (or up, down, fit)";

std::string preset_help(const std::string& given) {
    return "\"" + given + "\" is not a track height; use " + kPresets + ". No height changed.";
}

}  // namespace

TrackViewModel::TrackViewModel(TrackViewStore& store, TrackViewSource source, QObject* parent)
    : QObject(parent), store_(store), src_(std::move(source)) {}

void TrackViewModel::installCommands(CommandRegistry& local) {
    local.install("window.tracks_list", [this](const CommandContext&) {
        setOpen(!open_);
        return true;
    });
    local.install("track.height",
                  ExplainingHandler([this](const CommandContext& c, std::string& why) {
                      // On its target, or without one on the selected tracks.
                      const std::vector<int> rows =
                          targets_for(c, src_.selected ? src_.selected() : std::vector<int>{});
                      if (rows.empty()) {
                          why = "select a track first, then give its height: " +
                                std::string(kPresets);
                          return false;
                      }
                      return setHeights(rows, c.argument, why);
                  }));
    // The same three under ids of their own (ADR-0351), so a key map binds a
    // command and not an argument; track.height keeps taking them as words.
    for (const char* word : {"up", "down", "fit"}) {
        const std::string argument = word;
        local.install("track.height_" + argument,
                      ExplainingHandler([this, argument](const CommandContext& c, std::string& why) {
                          const std::vector<int> rows =
                              targets_for(c, src_.selected ? src_.selected() : std::vector<int>{});
                          if (rows.empty()) {
                              why = "select a track first";
                              return false;
                          }
                          return setHeights(rows, argument, why);
                      }));
    }
    local.install("track.hide", ExplainingHandler([this](const CommandContext& c, std::string& why) {
                      std::vector<int> rows =
                          targets_for(c, src_.selected ? src_.selected() : std::vector<int>{});
                      if (rows.empty()) {
                          why = "select the track to hide first";
                          return false;
                      }
                      const bool ok = hideTracks(rows, why);
                      // A track kept on screen because it is armed is a refusal
                      // the operator must see, not a status line that fades.
                      if (!why.empty()) hold(why);
                      // The rest were hidden: the notice is held, the command still ran.
                      if (ok) why.clear();
                      return ok;
                  }));
    local.install("track.show_all",
                  ExplainingHandler([this](const CommandContext&, std::string& why) {
                      return showAll(why);
                  }));
}

void TrackViewModel::setOpen(bool on) {
    if (on == open_) return;
    open_ = on;
    emit openChanged();
}

void TrackViewModel::checkSession() const {
    const std::string id = src_.session_id();
    if (id == seen_session_) return;
    seen_session_ = id;
    notice_.clear();
    header_views_ = 1;
}

int TrackViewModel::headerViews() const {
    checkSession();
    return header_views_;
}

bool TrackViewModel::toggleHeaderView(const QString& name) {
    checkSession();
    static const struct { const char* name; int bit; } kViews[] = {
        {"io", 1}, {"inserts", 2}, {"sends", 4}, {"fader", 8}};
    for (const auto& v : kViews) {
        if (name != QLatin1String(v.name)) continue;
        header_views_ ^= v.bit;
        emit headerViewsChanged();
        return true;
    }
    hold("\"" + name.toStdString() + "\" is not a header view; use io, inserts, sends or fader.");
    return false;
}

QString TrackViewModel::notice() const {
    checkSession();
    return notice_;
}

void TrackViewModel::dismissNotice() {
    if (notice_.isEmpty()) return;
    notice_.clear();
    emit noticeChanged();
}

void TrackViewModel::hold(const std::string& why) {
    checkSession();
    notice_ = QString::fromStdString(why);
    emit noticeChanged();
    emit heldNotice(notice_);
}

void TrackViewModel::sync() {
    if (src_.session_id() == announced_session_ && rows() == announced_rows_) return;
    touched();
}

void TrackViewModel::touched() {
    announced_session_ = src_.session_id();
    announced_rows_ = rows();
    ++generation_;
    emit changed();
    emit headerViewsChanged();
}

bool TrackViewModel::armed(int index) const { return src_.armed && src_.armed(index); }

TrackView TrackViewModel::view(int index) const {
    return store_.get(src_.session_id(), static_cast<std::uint32_t>(src_.track_id(index)));
}

void TrackViewModel::write(int index, const TrackView& v) {
    store_.set(src_.session_id(), static_cast<std::uint32_t>(src_.track_id(index)), v);
    touched();
}

bool TrackViewModel::valid(int index, std::string& why) const {
    if (index >= 0 && index < src_.count()) return true;
    why = "that track does not exist";
    return false;
}

bool TrackViewModel::active() const {
    checkSession();
    const std::string id = src_.session_id();
    const int n = src_.count();
    if (id == cache_session_ && n == cache_count_ && generation_ == cache_generation_) {
        return cache_active_;
    }
    cache_active_ = false;
    for (int i = 0; i < n && !cache_active_; ++i) {
        const TrackView v = view(i);
        cache_active_ = v.hidden || v.height != TrackHeight::Medium || v.scale > 0.0;
    }
    cache_session_ = id;
    cache_count_ = n;
    cache_generation_ = generation_;
    return cache_active_;
}

RowSpec TrackViewModel::row(int index, std::uint64_t track) const {
    const TrackView v = store_.get(src_.session_id(), static_cast<std::uint32_t>(track));
    RowSpec s;
    s.scale = row_scale(v);
    s.lanes = s.scale >= kAutoLanesScale - 1e-9;
    // Whatever the store says, an armed track stays on screen.
    s.hidden = v.hidden && !armed(index);
    return s;
}

bool TrackViewModel::setHeight(int index, const std::string& preset, std::string& why) {
    TrackHeight h;
    if (!valid(index, why)) return false;
    TrackView v = view(index);
    if (preset == "up" || preset == "down") {
        h = step_height(v, preset == "up" ? 1 : -1);
        if (!(v.scale > 0.0) && h == v.height) {
            why = src_.name(index) + " is already at the " + (preset == "up" ? "tallest" : "smallest") +
                  " height. No height changed.";
            return false;
        }
    } else if (!parse_track_height(preset, h)) {
        why = preset_help(preset);
        return false;
    }
    v.height = h;
    v.scale = 0.0;
    write(index, v);
    return true;
}

bool TrackViewModel::hide(int index, std::string& why) {
    if (!valid(index, why)) return false;
    if (armed(index)) {
        why = src_.name(index) +
              " is record-armed and stays visible; disarm it to hide it. Nothing was hidden.";
        return false;
    }
    TrackView v = view(index);
    v.hidden = true;
    write(index, v);
    return true;
}

bool TrackViewModel::hideTracks(const std::vector<int>& rows, std::string& why) {
    if (rows.size() == 1) return hide(rows.front(), why);
    std::string kept;
    int kept_count = 0, hidden = 0;
    for (const int i : rows) {
        std::string ignored;
        if (!valid(i, ignored)) continue;
        if (armed(i)) {
            kept += (kept.empty() ? "" : ", ") + src_.name(i);
            ++kept_count;
            continue;
        }
        TrackView v = view(i);
        v.hidden = true;
        write(i, v);
        ++hidden;
    }
    if (kept_count == 0) {
        if (hidden == 0) why = "that track does not exist";
        return hidden > 0;
    }
    why = kept + (kept_count == 1 ? " is" : " are") + " record-armed and stay" +
          (kept_count == 1 ? "s" : "") + " visible; disarm " + (kept_count == 1 ? "it" : "them") +
          " to hide " + (kept_count == 1 ? "it." : "them.") +
          (hidden == 0 ? " Nothing was hidden." : "");
    return hidden > 0;
}

bool TrackViewModel::show(int index) {
    std::string why;
    if (!valid(index, why)) return false;
    TrackView v = view(index);
    if (!v.hidden) return true;
    v.hidden = false;
    write(index, v);
    return true;
}

bool TrackViewModel::showAll(std::string& why) {
    checkSession();
    if (store_.show_all(src_.session_id()) == 0) {
        why = "no track is hidden";
        return false;
    }
    touched();
    return true;
}

bool TrackViewModel::showOnly(const std::vector<int>& keep, std::string& armed_kept) {
    checkSession();
    armed_kept.clear();
    for (int i = 0; i < src_.count(); ++i) {
        TrackView v = view(i);
        const bool kept = std::find(keep.begin(), keep.end(), i) != keep.end();
        if (!kept && armed(i)) {
            armed_kept += (armed_kept.empty() ? "" : ", ") + src_.name(i);
            continue;
        }
        if (v.hidden == !kept) continue;
        v.hidden = !kept;
        write(i, v);
    }
    return true;
}

bool TrackViewModel::showOnlyHeld(const QList<int>& keep) {
    std::string armed_kept;
    const bool ok = showOnly(std::vector<int>(keep.begin(), keep.end()), armed_kept);
    if (!armed_kept.empty()) {
        hold(armed_kept + " is record-armed and stays visible; disarm it to hide it.");
    }
    return ok;
}

bool TrackViewModel::setHeightHeld(int index, const QString& preset) {
    std::string why;
    const bool ok = setHeight(index, preset.toStdString(), why);
    if (!ok) hold(why);
    return ok;
}

bool TrackViewModel::setHiddenHeld(int index, bool hidden) {
    std::string why;
    const bool ok = hidden ? hide(index, why) : show(index);
    if (!ok && !why.empty()) hold(why);
    return ok;
}

bool TrackViewModel::showAllHeld() {
    std::string why;
    const bool ok = showAll(why);
    if (!ok) hold(why);
    return ok;
}

int TrackViewModel::hiddenCount() const {
    int n = 0;
    for (int i = 0; i < src_.count(); ++i) n += view(i).hidden ? 1 : 0;
    return n;
}

QVariantList TrackViewModel::rows() const {
    checkSession();
    QVariantList out;
    for (int i = 0; i < src_.count(); ++i) {
        const TrackView v = view(i);
        QVariantMap m;
        m.insert(QStringLiteral("index"), i);
        m.insert(QStringLiteral("name"), QString::fromStdString(src_.name(i)));
        m.insert(QStringLiteral("height"), QString::fromLatin1(track_height_name(v.height)));
        // A drag left the row a height of its own, near that preset.
        m.insert(QStringLiteral("custom"), v.scale > 0.0);
        m.insert(QStringLiteral("hidden"), v.hidden);
        m.insert(QStringLiteral("armed"), armed(i));
        out.append(m);
    }
    return out;
}

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Track view (ADR-0106): the height of each track's row (one of six presets,
// or a height of its own left by a drag of the row's lower edge) and whether
// it is hidden, kept per session id. Interface state, never the session's:
// how the operator looks at a session is not in the session. Per-session
// state resets when a session opens: a store hands out a view only for the
// id it was asked about, so one session's hidden tracks never leak into the
// next.
//
// Qt-free and display-free; the tests drive it directly.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace sonora::ui {

// Smallest first: stepping a height up or down walks this order.
enum class TrackHeight { Mini, Small, Medium, Large, Jumbo, Extreme };
constexpr TrackHeight kTrackHeights[] = {TrackHeight::Mini,  TrackHeight::Small, TrackHeight::Medium,
                                         TrackHeight::Large, TrackHeight::Jumbo, TrackHeight::Extreme};

inline const char* track_height_name(TrackHeight h) {
    switch (h) {
        case TrackHeight::Mini: return "mini";
        case TrackHeight::Small: return "small";
        case TrackHeight::Medium: return "medium";
        case TrackHeight::Large: return "large";
        case TrackHeight::Jumbo: return "jumbo";
        case TrackHeight::Extreme: return "extreme";
    }
    return "medium";
}

// False for anything but the six names: an unknown preset is refused, not
// guessed.
inline bool parse_track_height(const std::string& name, TrackHeight& out) {
    for (TrackHeight h : kTrackHeights) {
        if (name == track_height_name(h)) {
            out = h;
            return true;
        }
    }
    return false;
}

struct TrackView {
    TrackHeight height = TrackHeight::Medium;
    bool hidden = false;
    // A height of the row's own, as a scale of the base row, left by a drag;
    // 0 while the row is at its preset. Last, so {height, hidden} still builds one.
    double scale = 0.0;
};

// Keyed by session id, then track id.
class TrackViewStore {
public:
    virtual ~TrackViewStore() = default;
    virtual TrackView get(const std::string& session_id, uint32_t track) const = 0;
    virtual void set(const std::string& session_id, uint32_t track, const TrackView& v) = 0;
    // Shows every hidden track; heights stay. Returns how many were shown.
    virtual uint32_t show_all(const std::string& session_id) = 0;
    virtual void forget(const std::string& session_id) = 0;

    // The aux buses and VCAs the Mix window does not draw, "a<id>" or "v<id>"
    // (ADR-0130 amendment). By id, so a strip added or removed moves nothing.
    virtual bool strip_hidden(const std::string& session_id, const std::string& key) const = 0;
    virtual void set_strip_hidden(const std::string& session_id, const std::string& key, bool hidden) = 0;
    virtual void show_all_strips(const std::string& session_id) = 0;
};

class FakeTrackViewStore final : public TrackViewStore {
public:
    TrackView get(const std::string& session_id, uint32_t track) const override {
        auto s = views_.find(session_id);
        if (s == views_.end()) return {};
        auto t = s->second.find(track);
        return t == s->second.end() ? TrackView{} : t->second;
    }
    void set(const std::string& session_id, uint32_t track, const TrackView& v) override {
        views_[session_id][track] = v;
    }
    uint32_t show_all(const std::string& session_id) override {
        uint32_t n = 0;
        auto s = views_.find(session_id);
        if (s == views_.end()) return 0;
        for (auto& [id, v] : s->second) {
            if (v.hidden) {
                v.hidden = false;
                ++n;
            }
        }
        return n;
    }
    void forget(const std::string& session_id) override {
        views_.erase(session_id);
        strips_.erase(session_id);
    }
    bool strip_hidden(const std::string& session_id, const std::string& key) const override {
        const auto s = strips_.find(session_id);
        return s != strips_.end() && s->second.count(key) != 0;
    }
    void set_strip_hidden(const std::string& session_id, const std::string& key, bool hidden) override {
        if (hidden) strips_[session_id].insert(key);
        else if (strips_.count(session_id) != 0) strips_[session_id].erase(key);
    }
    void show_all_strips(const std::string& session_id) override { strips_.erase(session_id); }

private:
    std::map<std::string, std::map<uint32_t, TrackView>> views_;
    std::map<std::string, std::set<std::string>> strips_;
};

// The store a machine keeps: one JSON file beside the preferences, every
// session's views in it by session id (ADR-0106). Per machine, never in the
// session file: opening the session elsewhere shows it plain.
//
// An empty path keeps it in memory (a picture, a test).
class TrackViews final : public TrackViewStore {
public:
    // $SONORA_TRACK_VIEWS_FILE, else $XDG_CONFIG_HOME/sonora/track-views.json.
    static std::string default_path();

    explicit TrackViews(std::string path = {}) : path_(std::move(path)) {}

    // A missing file is not a fault. A file that does not parse, or has an
    // unexpected shape, is ignored whole and `why` says so: a view is never
    // worth refusing to start for. Entries naming an unknown height are
    // dropped one by one.
    bool load(std::string& why);

    TrackView get(const std::string& session_id, uint32_t track) const override;
    void set(const std::string& session_id, uint32_t track, const TrackView& v) override;
    uint32_t show_all(const std::string& session_id) override;
    void forget(const std::string& session_id) override;
    bool strip_hidden(const std::string& session_id, const std::string& key) const override;
    void set_strip_hidden(const std::string& session_id, const std::string& key, bool hidden) override;
    void show_all_strips(const std::string& session_id) override;

    // Why the last write failed, empty when it succeeded. The change itself
    // stands for this run; the model holds the text for the operator.
    const std::string& save_error() const { return save_error_; }
    // The tracks with a non-default view in `session_id`.
    uint32_t customised(const std::string& session_id) const;

private:
    void save();

    std::string path_;
    std::string save_error_;
    std::map<std::string, std::map<uint32_t, TrackView>> views_;
    std::map<std::string, std::set<std::string>> strips_;
};

}  // namespace sonora::ui

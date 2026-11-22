// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the operator chose for online references (ADR-0350, plan section 3.5),
// kept apart from every session. OFF on a fresh profile; a missing key is its
// default. The acknowledgement carries the version of the notice text it
// answered and the local date, so a changed text asks again.
#pragma once

#include <string>

#include "sonora/analyze/refx_online.h"

namespace sonora::ui {

class OnlineRefsPrefsStore {
public:
    virtual ~OnlineRefsPrefsStore() = default;
    virtual bool enabled() const = 0;
    virtual void set_enabled(bool on) = 0;
    virtual int ack_version() const = 0;
    virtual std::string ack_date() const = 0;  // local date, "YYYY-MM-DD"; "" never
    virtual void set_ack(int version, const std::string& date) = 0;
    virtual bool keep_audio() const = 0;
    virtual void set_keep_audio(bool on) = 0;
    virtual std::string ytdlp_path() const = 0;
    virtual void set_ytdlp_path(const std::string& path) = 0;
};

inline analyze::OnlinePrefs online_prefs_of(const OnlineRefsPrefsStore& s) {
    analyze::OnlinePrefs p;
    p.enabled = s.enabled();
    p.ack_version = s.ack_version();
    p.keep_audio = s.keep_audio();
    p.ytdlp_path = s.ytdlp_path();
    return p;
}

class MemoryOnlineRefsPrefs final : public OnlineRefsPrefsStore {
public:
    bool enabled() const override { return enabled_; }
    void set_enabled(bool on) override { enabled_ = on; }
    int ack_version() const override { return ack_version_; }
    std::string ack_date() const override { return ack_date_; }
    void set_ack(int version, const std::string& date) override {
        ack_version_ = version;
        ack_date_ = date;
    }
    bool keep_audio() const override { return keep_audio_; }
    void set_keep_audio(bool on) override { keep_audio_ = on; }
    std::string ytdlp_path() const override { return ytdlp_path_; }
    void set_ytdlp_path(const std::string& path) override { ytdlp_path_ = path; }

private:
    bool enabled_ = false;
    int ack_version_ = 0;
    std::string ack_date_;
    bool keep_audio_ = false;
    std::string ytdlp_path_;
};

}  // namespace sonora::ui

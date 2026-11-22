// SPDX-License-Identifier: GPL-3.0-or-later
//
// A scripted RefxSource for tests: no process, no engine, no clock. The
// script is a queue of progress steps, then the outcome.
#pragma once

#include <deque>
#include <string>

#include "refx_source.h"

namespace sonora::ui {

class FakeRefxSource final : public RefxSource {
public:
    bool available(std::string& why) const override {
        why = unavailable_why;
        return unavailable_why.empty();
    }
    bool start(const std::string& path, std::string& error) override {
        last_path = path;
        ++starts;
        cancelled = false;
        if (!start_error.empty()) {
            error = start_error;
            return false;
        }
        return true;
    }
    bool poll(RefxProgress& progress, RefxOutcome& out) override {
        if (!cancelled && !steps.empty()) {
            progress = steps.front();
            steps.pop_front();
            return false;
        }
        out = outcome;
        if (cancelled) out.kind = RefxOutcome::Kind::Cancelled;
        return true;
    }
    void cancel() override { cancelled = true; }
    bool register_style(const std::string& json, std::string& tag, std::string& error) override {
        registered.push_back(json);
        if (!register_error.empty()) {
            error = register_error;
            return false;
        }
        tag = style_tag;
        return true;
    }

    std::string unavailable_why;
    std::string start_error;
    std::string register_error;
    std::string style_tag = "ref1";
    std::deque<RefxProgress> steps;
    RefxOutcome outcome;
    std::string last_path;
    std::deque<std::string> registered;
    int starts = 0;
    bool cancelled = false;
};

// A small report in the wire shape: a vocal with a matched reverb and an
// approximate delay, a guitar whose reverb was not reached, and one
// unreached entry. No file name, no path.
inline std::string sample_refx_report(bool non_commercial = true) {
    const std::string sha(64, 'a');
    std::string j = "{\"format\":\"sonora.refx/1\",\"reference\":{\"sha256\":\"" + sha +
        "\",\"duration_s\":201.5,\"sample_rate\":44100,\"tempo_bpm\":96},"
        "\"separation\":{\"model\":\"stem-split-4\",\"non_commercial\":";
    j += non_commercial ? "true" : "false";
    j += ",\"stems\":[{\"name\":\"vocals\",\"leak_db\":-24,\"confidence\":0.8}]},"
         "\"stems\":[{\"role\":\"vocal\",\"effects\":["
         "{\"kind\":\"reverb\",\"params\":[{\"id\":\"decay_s_1k\",\"value\":1.8},"
         "{\"id\":\"predelay_ms\",\"value\":28},{\"id\":\"wet_db\",\"value\":-16}],"
         "\"grade\":\"matched\",\"reason\":\"gaps in the vocal show the tail\",\"method\":\"dsp\"},"
         "{\"kind\":\"delay\",\"params\":[{\"id\":\"time_ms\",\"value\":312.5}],"
         "\"grade\":\"approximate\",\"reason\":\"echo faint under the lead\",\"method\":\"dsp\"}]},"
         "{\"role\":\"guitar\",\"effects\":["
         "{\"kind\":\"reverb\",\"params\":[],\"grade\":\"not_reached\","
         "\"reason\":\"guitar stem bleed estimated -9 dB\",\"method\":\"dsp\"}]}],"
         "\"chain\":[],\"search\":{\"distance\":0.3,\"iterations\":40,\"time_s\":12,\"seed\":1},"
         "\"unreached\":[\"not reachable with the native chain: missing modulation\"]}";
    return j;
}

}  // namespace sonora::ui

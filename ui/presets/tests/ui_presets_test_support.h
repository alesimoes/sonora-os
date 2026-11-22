// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by the ui_presets tests: CHECK, a resolver that knows the guitar
// chain's plugins, a session with one track and a real History.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>

#include "sonora/model/history.h"
#include "sonora/ui_presets/preset_apply.h"

#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

namespace ui_presets_test {

class FakeResolver : public sonora::ui_presets::PresetPluginResolver {
public:
    bool resolve(const std::string& id, sonora::ui_presets::ResolvedPlugin& out,
                 std::string& why) override {
        if (missing == id) {
            why = "The " + id + " plugin is not installed here.";
            return false;
        }
        out.ref.id = "urn:sonora:native:" + id;
        out.ref.name = id;
        out.param_keys = {"drive", "shape", "mode", "focus", "tone", "input",
                          "bell1_freq", "bell1_gain", "bell2_freq", "bell2_gain",
                          "bell3_freq", "bell3_gain", "bell4_freq", "bell4_gain"};
        if (id == "eq") out.param_keys.erase(out.param_keys.begin(), out.param_keys.begin() + 6);
        return true;
    }
    std::string missing;
};

class FakeNeuralProbe : public sonora::ui_presets::NeuralAssetProbe {
public:
    bool installed(const std::string& sha) const override { return sha == have; }
    std::string have;
};

struct Session {
    sonora::model::History h;
    sonora::model::Id track = 0;
    sonora::model::Id next = 0;
    Session() : h(sonora::model::new_session(settings())) {
        sonora::model::AddTrack t;
        t.track = h.current().next_id;
        t.playlist = t.track + 1;
        t.name = "Guitar";
        t.playlist_name = "Guitar.01";
        t.mix.input = {0};
        std::string err;
        if (!h.apply(t, err)) std::fprintf(stderr, "setup: %s\n", err.c_str());
        track = t.track;
        next = h.current().next_id;
    }
    static sonora::model::SessionSettings settings() {
        sonora::model::SessionSettings s;
        s.name = "Test";
        return s;
    }
    std::function<sonora::model::Id()> ids() {
        return [this] { return next++; };
    }
    const std::vector<sonora::model::Insert>& inserts() const {
        return h.current().edit->tracks[0]->inserts;
    }
};

}  // namespace ui_presets_test

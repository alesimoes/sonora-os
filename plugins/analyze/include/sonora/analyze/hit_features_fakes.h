// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fake hit map and extractor (ADR-0325 §7) for the window's hit strip and
// the orchestration before slice D1c measures anything. No audio is read.
#pragma once

#include <string>

#include "sonora/analyze/hit_features.h"

namespace sonora::analyze::fakes {

// `clean` used hits every 0.5 s from 10 s, then one excluded for each reason
// the window shows.
inline HitMap fake_hit_map(InstrumentClass cls = InstrumentClass::Kick, int clean = kDefaultCleanHits) {
    HitMap m;
    m.cls = cls;
    m.window_ms = hit_window_ms(cls);
    float t = 10.0f;
    for (int i = 0; i < clean; ++i, t += 0.5f) m.hits.push_back({t, -6.0f - 0.25f * float(i % 3), true, ""});
    m.hits.push_back({t, -7.5f, false, "cymbal crash in the window"});
    m.hits.push_back({t + 0.5f, -8.0f, false, "another onset in the window"});
    m.hits.push_back({t + 1.0f, -6.5f, false, "excluded by you"});
    return m;
}

// Returns a fixed map for any input of the right class.
class FakeHitExtractor final : public HitExtractor {
public:
    explicit FakeHitExtractor(int clean = kDefaultCleanHits) : clean_(clean) {}
    bool extract(const float*, std::size_t frames, double, InstrumentClass cls, HitMap& out,
                 std::string& error) override {
        if (frames == 0 || cls == InstrumentClass::Guitar) {
            error = "hits: no drum region to analyse";
            return false;
        }
        out = fake_hit_map(cls, clean_);
        return true;
    }

private:
    int clean_;
};

}  // namespace sonora::analyze::fakes

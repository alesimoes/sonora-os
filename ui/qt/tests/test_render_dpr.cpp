// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0377 §3, without a window: at a device pixel ratio of 1, 1.5 and 2 the
// waveform is one column a device pixel (width 1/dpr, every column on a
// device pixel, as many columns as the clip covers device pixels) and a fade
// curve is a line with no gap column. A selection change rebuilds no
// waveform column and reads no peak (§1).
#include <cmath>
#include <cstdio>
#include <set>

#include "edit_controller.h"
#include "peak_source.h"
#include "theme.h"
#include "timeline_document.h"
#include "timeline_scene.h"

using namespace sonora::ui;
using namespace sonora::ui::model;

namespace {

int checks = 0;
#define OK(cond)                                                                 \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
        ++checks;                                                                \
    } while (0)

constexpr uint32_t kRate = 48000;

class Flat final : public PeakSource {
public:
    void peaks(Id, uint16_t, Frames, double, int count, PeakPair* out) const override {
        ++calls;
        for (int i = 0; i < count; ++i) out[i] = {-0.5f, 0.5f};
    }
    mutable int calls = 0;
};

// One mono region from 0.5 s to 5.5 s with a one-second fade in.
Snapshot one_region() {
    Snapshot s = make_empty_session(1, kRate);
    auto pool = std::make_shared<SourcePool>();
    Source src;
    src.id = 100;
    src.path = "Audio Files/take.wav";
    src.length = kRate * 60;
    pool->sources.push_back(src);
    s.sources = pool;
    s.next_id = 101;
    auto edit = std::make_shared<EditState>(*s.edit);
    auto t = std::make_shared<TrackEdit>(*edit->tracks[0]);
    auto p = std::make_shared<Playlist>(*t->playlists[0]);
    Region r;
    r.id = 10;
    r.position = kRate / 2;
    r.length = kRate * 5;
    r.channels = {{100, 0}};
    r.fade_in.length = kRate;
    p->regions = {r};
    t->playlists[0] = p;
    edit->tracks[0] = t;
    s.edit = edit;
    return s;
}

int test_columns_follow_device_pixels() {
    const Snapshot snap = one_region();
    ModelDocument doc(snap);
    EditController ctl(doc);
    ctl.set_viewport(1000, 300);
    const Flat peaks;
    for (double dpr : {1.0, 1.5, 2.0}) {
        ViewState v = ctl.view();
        v.dpr = dpr;
        Scene scene;
        build_timeline_scene(doc.snapshot(), v, ctl.selection(), ctl.drag(), false,
                             GridValue::Beat, peaks, scene);
        const double x0 = v.x_of(kRate / 2), x1 = v.x_of(kRate / 2 + kRate * 5);
        const auto expected = static_cast<std::size_t>(std::ceil(x1 * dpr) - std::floor(x0 * dpr));
        OK(scene.waves.size() == expected);
        OK(scene.stats.wave_columns == expected);
        OK(scene.stats.peak_calls == 1);
        for (const SceneRect& r : scene.waves) {
            OK(std::fabs(r.w - 1.0 / dpr) < 1e-5);
            OK(std::fabs(r.x * dpr - std::round(r.x * dpr)) < 1e-3);  // on a device pixel
        }
        // The fade line: every device column under the fade has a piece of it.
        std::set<long> cols;
        for (const SceneRect& r : scene.top) {
            if (r.argb == theme::kFadeLine) cols.insert(std::lround(r.x * dpr));
        }
        const double fx1 = v.x_of(kRate / 2 + kRate);
        OK(!cols.empty());
        OK(static_cast<long>(cols.size()) == *cols.rbegin() - *cols.begin() + 1);
        OK(static_cast<double>(cols.size()) >= std::floor((fx1 - x0) * dpr));
    }
    return 0;
}

int test_selection_keeps_the_waves() {
    const Snapshot snap = one_region();
    ModelDocument doc(snap);
    EditController ctl(doc);
    ctl.set_viewport(1000, 300);
    const Flat peaks;
    Scene scene;
    build_timeline_scene(doc.snapshot(), ctl.view(), ctl.selection(), ctl.drag(), false,
                         GridValue::Beat, peaks, scene);
    const std::size_t waves = scene.waves.size();
    const std::size_t decor = scene.rects.size() + scene.top.size();
    OK(waves > 0);
    Selection sel = ctl.selection();
    sel.region = 10;
    peaks.calls = 0;
    build_timeline_scene(doc.snapshot(), ctl.view(), sel, ctl.drag(), false, GridValue::Beat,
                         peaks, scene, {}, nullptr, false, /*waves=*/false);
    OK(peaks.calls == 0);
    OK(scene.stats.wave_columns == 0 && scene.stats.peak_calls == 0);
    OK(scene.waves.size() == waves);                          // kept as they were
    OK(scene.rects.size() + scene.top.size() > decor);        // the outline is new
    const SceneRect* outline = nullptr;
    for (const SceneRect& r : scene.top) {
        if (r.argb == theme::kRegionSelectedOutline) outline = &r;
    }
    OK(outline != nullptr);
    return 0;
}

}  // namespace

int main() {
    if (test_columns_follow_device_pixels() != 0) return 1;
    if (test_selection_keeps_the_waves() != 0) return 1;
    std::printf("ui_render_dpr: %d checks\n", checks);
    return 0;
}

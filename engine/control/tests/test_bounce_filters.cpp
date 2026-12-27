// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip filters in an offline bounce (ADR-0371): the render's session
// takes them from the document as the live one does (apply_mix), and runs
// the same filter bank at the same place. A track's pre-fader render with
// its filters in is the bank's output on the render with them out, to
// -120 dBFS; with them out it is unchanged, bit for bit; and a track
// without filters beside it is untouched. The input trim and the phase
// switch before them (ADR-0387) are in the bounce too.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "bounce_source_rig.h"
#include "sonora/bounce.h"
#include "sonora/bounce_source.h"
#include "sonora/dsp/track_filter_bank.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

#define CHECK_OK(call, err)                                              \
    do {                                                                 \
        if (!(call)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         (err).c_str());                                 \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora;
using namespace bounce_source_rig;

int render_pre(const Rig& r, const model::Snapshot& snap, model::Id track, const std::string& name,
               std::vector<float>& out, std::string& err) {
    api::BounceOptions o;
    if (!api::parse_bounce_argument("source=tracks:" + std::to_string(track) + " tap=prefader", o,
                                    err)) {
        return 1;
    }
    o.file = api::BounceFile::Wav;
    o.format = api::BounceFormat::Float32;
    o.name = name;
    StemsPlan plan;
    if (!bounce_source_plan(snap, o, plan, err)) return 1;
    BounceHooks hooks;
    BounceResult res;
    if (!bounce_offline(bounce_render_snapshot(snap, o, plan), r.dir, o, hooks, res, err)) return 1;
    return read_stereo(r.dir + "/" + res.relative_path, out) ? 0 : 1;
}

model::TrackFilters engaged() {
    model::TrackFilters f;
    f.hp = {true, 200.0f, model::kFilterSlopeSteep};
    f.lp = {true, 2000.0f, model::kFilterSlopeGentle};
    return f;
}

dsp::TrackFilterParams engaged_params() {
    dsp::TrackFilterParams p;
    p.hp_on = true;
    p.hp_hz = 200.0f;
    p.hp_steep = true;
    p.lp_on = true;
    p.lp_hz = 2000.0f;
    return p;
}

model::Snapshot with_filters(model::Snapshot s, model::Id track, const model::TrackFilters& f) {
    for (model::TrackMix& m : s.mix.tracks)
        if (m.track == track) m.filters = f;
    return s;
}

int the_bounce_is_the_live_chain() {
    Rig r;
    std::string err;
    CHECK_OK(make_rig(r, "bounce_filters_t1", err), err);
    const model::Snapshot snap = r.doc->current();
    const model::Id t0 = r.track_id(0);

    std::vector<float> dry, again, wet;
    CHECK_OK(render_pre(r, snap, t0, "Dry", dry, err) == 0, err);
    // Filters out: what every older session rendered, bit for bit.
    model::Snapshot out = with_filters(snap, t0, engaged());
    for (model::TrackMix& m : out.mix.tracks)
        if (m.track == t0) m.filters.hp.enabled = m.filters.lp.enabled = false;
    CHECK_OK(render_pre(r, out, t0, "Out", again, err) == 0, err);
    CHECK(worst_difference(dry, again) == 0.0);

    CHECK_OK(render_pre(r, with_filters(snap, t0, engaged()), t0, "Wet", wet, err) == 0, err);
    CHECK(worst_difference(dry, wet) > 0.001);

    // The bank on the dry render's left side, as the live chain runs it.
    std::vector<float> ref(static_cast<std::size_t>(kLength));
    for (int64_t i = 0; i < kLength; ++i) ref[static_cast<std::size_t>(i)] = dry[static_cast<std::size_t>(i) * 2];
    dsp::TrackFilterBank bank(kRate);
    bank.set_target(engaged_params());
    bank.snap();
    float* planes[1] = {ref.data()};
    bank.process(planes, 1, static_cast<uint32_t>(kLength));
    double worst = 0.0;
    for (int64_t i = 0; i < kLength; ++i) {
        const std::size_t k = static_cast<std::size_t>(i);
        worst = std::fmax(worst, std::fabs(double(wet[k * 2]) - ref[k]));
        worst = std::fmax(worst, std::fabs(double(wet[k * 2 + 1]) - ref[k]));
    }
    std::printf("bounce vs live chain: worst difference %.3g (%.1f dBFS)\n", worst,
                worst > 0.0 ? 20.0 * std::log10(worst) : -999.0);
    CHECK(worst <= std::pow(10.0, -120.0 / 20.0));

    // Another track's render does not hear track 0's filters.
    const model::Id t2 = r.track_id(2);
    std::vector<float> other, other_wet;
    CHECK_OK(render_pre(r, snap, t2, "Other", other, err) == 0, err);
    CHECK_OK(render_pre(r, with_filters(snap, t0, engaged()), t2, "OtherWet", other_wet, err) == 0,
             err);
    CHECK(worst_difference(other, other_wet) == 0.0);
    return 0;
}

int the_bounce_has_the_trim_and_the_flip() {
    Rig r;
    std::string err;
    CHECK_OK(make_rig(r, "bounce_filters_t2", err), err);
    model::Snapshot snap = r.doc->current();
    const model::Id t0 = r.track_id(0);
    std::vector<float> dry, wet;
    CHECK_OK(render_pre(r, snap, t0, "Dry", dry, err) == 0, err);
    for (model::TrackMix& m : snap.mix.tracks)
        if (m.track == t0) m.input_stage = {6.0f, true};
    CHECK_OK(render_pre(r, snap, t0, "Flipped", wet, err) == 0, err);
    CHECK(wet.size() == dry.size());
    const double gain = -std::pow(10.0, 6.0 / 20.0);
    double worst = 0.0;
    for (std::size_t i = 0; i < dry.size(); ++i) {
        worst = std::fmax(worst, std::fabs(double(wet[i]) - gain * dry[i]));
    }
    CHECK(worst <= std::pow(10.0, -120.0 / 20.0));
    return 0;
}

}  // namespace

int main() {
    if (the_bounce_is_the_live_chain() != 0) return 1;
    if (the_bounce_has_the_trim_and_the_flip() != 0) return 1;
    std::puts("bounce_filters: ok");
    return 0;
}

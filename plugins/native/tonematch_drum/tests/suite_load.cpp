// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's load side against its bars (suite_load.h).
#include "suite_load.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "sonora/native/tonematch_drum.h"
#include "test_data.h"

namespace sonora::native::suites::tonematch_drum_load {

namespace {

using measure::Chans;
using measure::Suite;
namespace td = tmd_test;
namespace tmd = tonematch_drum;
using tmd::Variant;

const char* variant_name(Variant v) { return v == Variant::Feather ? "feather" : v == Variant::Eco ? "eco" : "none"; }

template <class Hook>
std::vector<float> run_blocks(Processor& p, const std::vector<float>& x, Hook hook) {
    std::vector<float> y(x.size());
    for (std::size_t pos = 0; pos < x.size(); pos += 128) {
        const auto m = static_cast<std::uint32_t>(std::min<std::size_t>(128, x.size() - pos));
        hook(pos / 128);
        const float* in[1] = {x.data() + pos};
        float* out[1] = {y.data() + pos};
        p.process(AudioBuffers{in, out, nullptr, 1, 0, m}, nullptr, 0, Transport{});
    }
    return y;
}

double max_step(const std::vector<float>& v, std::size_t from, std::size_t to) {
    double m = 0.0;
    for (std::size_t i = from + 1; i < to; ++i) m = std::max(m, static_cast<double>(std::fabs(v[i] - v[i - 1])));
    return m;
}

}  // namespace

void eco_fallback(Suite& s) {
    const ampcab::NamModel feather = td::nam("feather.nam");
    const ampcab::NamModel eco = td::nam("lstm_1x16.nam");
    // Automatic: a feather model over class E falls back to its eco
    // variant. The over-budget model is the trainer's "standard" WaveNet,
    // which the plan never produces because it misses class E; on a
    // machine fast enough to run it inside the bars the fallback is not
    // reached, and that is reported, not failed.
    auto p = make_tonematch_drum();
    const ampcab::NamModel standard = td::nam("standard.nam");
    std::string msg;
    const auto r = p->load_models(standard, &eco, msg);
    const tmd::Status st = p->status();
    if (st.playing == Variant::Feather) {
        s.info("auto variant: the standard WaveNet fits class E on this machine; fallback not reached", st.p999_us,
               "us p99.9");
    } else {
        const bool ok =
            r == TonematchDrum::LoadResult::Ok && st.playing == Variant::Eco && st.text.find("eco variant") == 0;
        s.check("auto variant, model over class E: the eco variant plays and the status says so", ok ? 1 : 0, 1, ok,
                "", st.text);
    }
    // "timbre_variant" feather with no feather to hear: nothing plays, and
    // the notice says so (never a silent substitution).
    auto q = make_tonematch_drum();
    q->set_budget(tmd::Budget{1e12, 1e12});
    measure::set(*q, "timbre_variant", 3.0f);
    const auto rq = q->load_models(feather, nullptr, msg);
    const bool none = rq == TonematchDrum::LoadResult::Refused && q->status().playing == Variant::None &&
                      q->notice().find("no eco variant") != std::string::npos;
    s.check("timbre_variant eco without an eco variant: refused with a notice", none ? 1 : 0, 1, none, "",
            variant_name(q->status().playing) + std::string(": ") + q->notice());
}

void refused(Suite& s) {
    const ampcab::NamModel feather = td::nam("feather.nam");
    const ampcab::NamModel eco = td::nam("lstm_1x16.nam");
    const Chans x = measure::noise(48000.0, -6.0, 0.25, 3u, 1);
    // Nothing fits a zero budget: both refused, the input passes, the
    // notice is held and names class E.
    {
        auto p = make_tonematch_drum();
        p->set_budget(tmd::Budget{1e-6, 1e-6});
        std::string msg;
        const auto r = p->load_models(feather, &eco, msg);
        p->prepare(48000.0, 128, 1);
        const Chans y = measure::render(*p, x);
        double e = 0.0;
        for (std::size_t n = 0; n < x[0].size(); ++n)
            e = std::max(e, static_cast<double>(std::fabs(y[0][n] - x[0][n])));
        const tmd::Status st = p->status();
        const bool held = r == TonematchDrum::LoadResult::Refused && st.playing == Variant::None &&
                          p->notice().find("class E") != std::string::npos && st.text == p->notice();
        s.check("both variants over class E: refused, the notice is held and names class E", held ? 1 : 0, 1, held,
                "", p->notice());
        s.check("both variants refused: the input passes unchanged", e, 0.0, e == 0.0, "linear");
    }
    // Timbre off by the owner: the models stay, nothing plays, no notice.
    {
        auto p = make_tonematch_drum();
        p->set_budget(tmd::Budget{1e12, 1e12});
        measure::set(*p, "timbre_variant", 0.0f);
        std::string msg;
        const auto r = p->load_models(feather, &eco, msg);
        p->prepare(48000.0, 128, 1);
        const Chans y = measure::render(*p, x);
        double e = 0.0;
        for (std::size_t n = 0; n < x[0].size(); ++n)
            e = std::max(e, static_cast<double>(std::fabs(y[0][n] - x[0][n])));
        const bool off = r == TonematchDrum::LoadResult::Ok && p->status().playing == Variant::None &&
                         p->status().text == tmd::kTimbreOffText && p->notice().empty() && e == 0.0;
        s.check("timbre_variant off: the input passes, status \"Timbre off\", no notice", off ? 1 : 0, 1, off, "",
                p->status().text);
    }
    // A file that is not a content-addressed asset is refused at the slot.
    auto q = make_tonematch_drum();
    std::string err;
    const bool loaded = q->files()->load(0, td::data("feather.nam"), err);
    const bool refused_ok = !loaded && q->status().playing == Variant::None && !q->notice().empty();
    s.check("file slot: a .nam whose name is not its sha256 is refused with a notice", refused_ok ? 1 : 0, 1,
            refused_ok, "", err);
}

// From the feather network to the small WaveNet mid-signal: the amp's
// hand-over (out, hold, in) leaves no click; the old model is exact before
// and the new one exact once its receptive field has seen the signal.
void change_of_model(Suite& s) {
    const double fs = 48000.0;
    const std::vector<float> x = measure::sine(fs, 1000.0, -6.0, 1.0, 1)[0];
    const ampcab::NamModel a = td::nam("feather.nam");
    const ampcab::NamModel b = td::nam("tiny.nam");
    auto make = [&](const ampcab::NamModel& m) {
        auto p = make_tonematch_drum();
        p->set_budget(tmd::Budget{1e12, 1e12});
        std::string msg;
        p->load_models(m, nullptr, msg);
        p->prepare(fs, 128, 1);
        return p;
    };
    auto pa = make(a);
    auto pb = make(b);
    const auto ya = run_blocks(*pa, x, [](std::size_t) {});
    const auto yb = run_blocks(*pb, x, [](std::size_t) {});
    const double ref_step = std::max(max_step(ya, 20000, 40000), max_step(yb, 20000, 40000));

    auto p = make(a);
    std::string msg;
    TonematchDrum::LoadResult first = TonematchDrum::LoadResult::Refused;
    const std::size_t at = 100;
    const auto y = run_blocks(*p, x, [&](std::size_t blk) {
        if (blk == at) first = p->load_models(b, nullptr, msg);
    });
    s.check("a change of model while the audio runs is accepted", first == TonematchDrum::LoadResult::Ok ? 1 : 0, 1,
            first == TonematchDrum::LoadResult::Ok, "", msg);
    const std::size_t from = at * 128;
    double before = 0.0, after = 0.0;
    bool finite = true;
    for (std::size_t i = 0; i < from; ++i) before = std::max(before, static_cast<double>(std::fabs(y[i] - ya[i])));
    // The hand-over (4 ms out, 4 ms held, 4 ms in) and then the tiny
    // network's receptive field: 60 blocks is well past both.
    for (std::size_t i = (at + 60) * 128; i < y.size(); ++i)
        after = std::max(after, static_cast<double>(std::fabs(y[i] - yb[i])));
    for (float v : y) finite = finite && std::isfinite(v);
    s.check_le("before the change: identical to the old model alone", before, 0.0, "linear");
    s.check_le("after the change: the new model alone, max |difference|", after, 1e-6, "linear");
    s.check("across the change: output finite", finite ? 1 : 0, 1, finite, "");
    s.check_le("largest sample step across the change / steady sine's", max_step(y, from, y.size()) / ref_step,
               s.bar("tonematch_drum.change_step_ratio"), "ratio", "no click");
}

}  // namespace sonora::native::suites::tonematch_drum_load

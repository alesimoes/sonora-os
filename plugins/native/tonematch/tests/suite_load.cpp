// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match's load side against its bars (suite_load.h).
#include "suite_load.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "sonora/native/tonematch.h"
#include "test_data.h"

namespace sonora::native::suites::tonematch_load {

namespace {

using measure::Chans;
using measure::Suite;
namespace td = tonematch_test;
using tonematch::Variant;

const char* variant_name(Variant v) {
    return v == Variant::Model ? "model" : v == Variant::Eco ? "eco" : "none";
}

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
    const std::vector<float> x = td::read_f32(td::data("input.f32"));
    const std::vector<float> ref = td::read_f32(td::data("lstm_1x16.ref.f32"));

    // "model_variant" eco: the eco network plays, exactly the reference's.
    {
        auto p = make_tonematch();
        p->set_budget(tonematch::Budget{1e12, 1e12});
        measure::set(*p, "model_variant", 2.0f);
        std::string msg;
        const auto r = p->load_models(feather, &eco, msg);
        p->prepare(48000.0, 128, 1);
        const Chans y = measure::render(*p, Chans{x});
        double e = 0.0;
        for (std::size_t n = 0; n < ref.size() && n < y[0].size(); ++n)
            e = std::max(e, static_cast<double>(std::fabs(y[0][n] - ref[n])));
        const bool eco_on = r == Tonematch::LoadResult::Ok && p->status().playing == Variant::Eco;
        s.check("model_variant eco: the eco variant plays", eco_on ? 1 : 0, 1, eco_on, "",
                variant_name(p->status().playing));
        s.check_le("model_variant eco: output vs the reference's LSTM 1x16, max |difference|", e,
                   s.bar("tonematch.equiv_abs"), "linear");
    }
    // Automatic: a model over class E falls back to its eco variant. The
    // over-budget model is the trainer's "standard" WaveNet, which the plan
    // never produces because it misses class E (plan §3.1); on a machine
    // fast enough to run it inside the bars the fallback is not reached,
    // and that is reported, not failed.
    {
        auto p = make_tonematch();
        const ampcab::NamModel standard = td::nam("standard.nam");
        std::string msg;
        const auto r = p->load_models(standard, &eco, msg);
        const tonematch::Status st = p->status();
        if (st.playing == Variant::Model) {
            s.info("auto variant: the standard WaveNet fits class E on this machine; fallback not reached",
                   st.p999_us, "us p99.9");
        } else {
            const bool ok = r == Tonematch::LoadResult::Ok && st.playing == Variant::Eco &&
                            st.text.find("eco variant") == 0;
            s.check("auto variant, model over class E: the eco variant plays and the status says so", ok ? 1 : 0, 1,
                    ok, "", st.text);
        }
    }
}

void refused(Suite& s) {
    const ampcab::NamModel feather = td::nam("feather.nam");
    const ampcab::NamModel eco = td::nam("lstm_1x16.nam");
    // Nothing fits a zero budget: both refused, the input passes, the
    // notice is held and names the class E figure.
    auto p = make_tonematch();
    p->set_budget(tonematch::Budget{1e-6, 1e-6});
    std::string msg;
    const auto r = p->load_models(feather, &eco, msg);
    p->prepare(48000.0, 128, 1);
    const Chans x = measure::noise(48000.0, -6.0, 0.25, 3u, 1);
    const Chans y = measure::render(*p, x);
    double e = 0.0;
    for (std::size_t n = 0; n < x[0].size(); ++n) e = std::max(e, static_cast<double>(std::fabs(y[0][n] - x[0][n])));
    const tonematch::Status st = p->status();
    const bool held = r == Tonematch::LoadResult::Refused && st.playing == Variant::None &&
                      p->notice().find("class E") != std::string::npos && st.text == p->notice();
    s.check("both variants over class E: refused, the notice is held and names class E", held ? 1 : 0, 1, held, "",
            p->notice());
    s.check("both variants refused: the input passes unchanged", e, 0.0, e == 0.0, "linear");

    // A file that is not a content-addressed asset is refused at the slot.
    auto q = make_tonematch();
    std::string err;
    const bool loaded = q->files()->load(0, td::data("feather.nam"), err);
    const bool refused_ok = !loaded && q->status().playing == Variant::None && !q->notice().empty();
    s.check("file slot: a .nam whose name is not its sha256 is refused with a notice", refused_ok ? 1 : 0, 1,
            refused_ok, "", err);
}

// From the feather network to the small WaveNet mid-signal: the amp's
// hand-over (out, hold, in) leaves no click, the old model is exact before
// and the new one exact once its receptive field has seen the signal.
void change_of_model(Suite& s) {
    const double fs = 48000.0;
    const std::vector<float> x = measure::sine(fs, 1000.0, -6.0, 1.0, 1)[0];
    const ampcab::NamModel a = td::nam("feather.nam");
    const ampcab::NamModel b = td::nam("tiny.nam");
    auto steady = [&](const ampcab::NamModel& m) {
        auto p = make_tonematch();
        p->set_budget(tonematch::Budget{1e12, 1e12});
        std::string msg;
        p->load_models(m, nullptr, msg);
        p->prepare(fs, 128, 1);
        return run_blocks(*p, x, [](std::size_t) {});
    };
    const auto ya = steady(a), yb = steady(b);
    const double ref_step = std::max(max_step(ya, 20000, 40000), max_step(yb, 20000, 40000));

    auto p = make_tonematch();
    p->set_budget(tonematch::Budget{1e12, 1e12});
    std::string msg;
    p->load_models(a, nullptr, msg);
    p->prepare(fs, 128, 1);
    Tonematch::LoadResult first = Tonematch::LoadResult::Refused;
    const std::size_t at = 100;
    const auto y = run_blocks(*p, x, [&](std::size_t blk) {
        if (blk == at) first = p->load_models(b, nullptr, msg);
    });
    s.check("a change of model while the audio runs is accepted", first == Tonematch::LoadResult::Ok ? 1 : 0, 1,
            first == Tonematch::LoadResult::Ok, "", msg);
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
               s.bar("tonematch.change_step_ratio"), "ratio", "no click");
}

}  // namespace sonora::native::suites::tonematch_load

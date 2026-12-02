// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A's parameter table and what the parameters do to the audio:
// descriptor and hints, state round trip, bypass, mix, the stereo link, the
// quality modes' latency and the mono layout.
#include <cstring>
#include <set>

#include "sonora/native/state.h"
#include "test_util.h"

using namespace as2a_test;
using namespace sonora::native;
namespace m = sonora::measure;

namespace {

const ParamInfo* find(const Descriptor& d, const char* id) {
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (std::strcmp(d.params[i].id, id) == 0) return &d.params[i];
    return nullptr;
}

void descriptor_and_table() {
    auto p = make_as2a();
    const Descriptor& d = p->descriptor();
    expect(std::strcmp(d.id, "org.sonora.as2a") == 0 && std::strcmp(d.name, "AS-2A") == 0, "id and name");
    expect(d.state_version == 1 && d.min_channels == 1 && d.max_channels == 2 && d.sidechain, "layout, key input");
    const char* const ids[] = {"bypass", "peak_reduction", "gain", "mode", "sc_hp", "meter_mode",
                               "link", "mix", "external_sc", "quality"};
    expect(d.param_count == 10, "ten parameters");
    for (std::uint32_t i = 0; i < 10 && i < d.param_count; ++i)
        expect(std::strcmp(d.params[i].id, ids[i]) == 0, std::string("id order at ") + std::to_string(i));
    expect(find(d, "emphasis") == nullptr, "the reissue's emphasis is not carried");
    const ParamInfo* gain = find(d, "gain");
    expect(gain && gain->min == -12.0f && gain->max == 24.0f && gain->def == 0.0f, "gain -12..+24, default 0");
    const ParamInfo* pr = find(d, "peak_reduction");
    expect(pr && pr->min == 0.0f && pr->max == 100.0f && pr->def == 70.0f, "peak reduction 0..100, default 70");
    const ParamInfo* mode = find(d, "mode");
    expect(mode && mode->choice_count == 2 && mode->def == 0.0f, "mode: compress by default");
    const ParamInfo* hp = find(d, "sc_hp");
    expect(hp && hp->choice_count == 2 && hp->taper == Taper::Stepped && hp->def == 0.0f, "sc_hp off, stepped");
    const ParamInfo* mt = find(d, "meter_mode");
    expect(mt && mt->choice_count == 2 && mt->taper == Taper::Stepped && mt->def == 0.0f, "meter_mode GR, stepped");
    expect(find(d, "link") && find(d, "link")->def == 1.0f, "link on by default");
    expect(find(d, "mix") && find(d, "mix")->def == 100.0f, "mix 100 % by default");
    expect(find(d, "external_sc") && find(d, "external_sc")->def == 0.0f, "key off by default");
    const ParamInfo* q = find(d, "quality");
    expect(q && q->def == 0.0f && q->choice_count == 3 && q->reconfigures, "quality eco by default, reconfigures");
    const UiHints* ui = p->ui_hints();
    expect(ui != nullptr && ui->meter_count == 4, "hints with four meters");
    std::set<std::string> seen;
    for (std::uint32_t i = 0; ui && i < ui->param_count; ++i) {
        expect(find(d, ui->params[i].id) != nullptr, std::string("hint for a real parameter: ") + ui->params[i].id);
        expect(seen.insert(ui->params[i].id).second, std::string("one hint per parameter: ") + ui->params[i].id);
    }
    for (const char* id : {"peak_reduction", "gain", "mode", "sc_hp", "meter_mode"})
        expect(seen.count(id) == 1, std::string("the faceplate control has a hint: ") + id);
}

void state_round_trip() {
    auto a = make_as2a();
    const Params set = {{"peak_reduction", 33.0f}, {"gain", -4.5f}, {"mode", 1.0f}, {"sc_hp", 1.0f},
                        {"meter_mode", 1.0f},      {"link", 0.0f},  {"mix", 40.0f}, {"external_sc", 1.0f},
                        {"quality", 2.0f}};
    m::apply(*a, set);
    const std::string text = save_state(*a);
    auto b = make_as2a();
    std::string err;
    expect(load_state(*b, text, err), "load_state: " + err);
    for (const auto& kv : set) {
        const std::uint32_t i = m::param_index(*a, kv.first);
        expect(std::fabs(b->param(i) - kv.second) < 1e-3f, std::string("restored: ") + kv.first);
    }
    // meter_mode is only a view, yet it travels with the state.
    expect(b->param(m::param_index(*b, "meter_mode")) == 1.0f, "meter_mode saved");
    // A fresh instance and a state that says nothing hold the defaults.
    auto c = make_as2a();
    expect(load_state(*c, R"({"processor":"org.sonora.as2a","state_version":1,"params":{}})", err), "empty state: " + err);
    expect(c->param(m::param_index(*c, "peak_reduction")) == 70.0f, "an absent id takes its default");
}

void bypass_and_mix() {
    const Chans x = m::noise(kFs, -12.0, 0.5, 3, 2);
    {
        auto p = make({{"bypass", 1.0f}, {"peak_reduction", 100.0f}}, 2);
        const Chans y = run(*p, x);
        expect(max_abs_diff(y[0], x[0], x[0].size() / 2) < 1e-6 && max_abs_diff(y[1], x[1], x[1].size() / 2) < 1e-6,
               "bypass: the input, delayed by the latency (0 in eco)");
    }
    {
        auto p = make({{"mix", 0.0f}, {"peak_reduction", 100.0f}}, 2);
        const Chans y = run(*p, x);
        expect(max_abs_diff(y[0], x[0]) < 1e-6, "mix 0: the dry input exactly");
    }
    const Chans tone = m::sine(kFs, 1000.0, -12.0, 3.0, 1);
    const double full = reduction_db({{"peak_reduction", 100.0f}, {"mix", 100.0f}}, tone);
    const double half = reduction_db({{"peak_reduction", 100.0f}, {"mix", 50.0f}}, tone);
    expect(half > 0.5 && half < full, "mix 50 %: reduction between none and the full figure (" + num(half) + " / " + num(full) + ")");
}

void link_against_unlinked() {
    // 1 kHz in phase on both channels, left loud and right 34 dB lower.
    Chans x = m::sine(kFs, 1000.0, -6.0, 3.0, 2);
    for (auto& v : x[1]) v *= 0.02f;
    const double l_link = reduction_db({{"peak_reduction", 100.0f}, {"link", 1.0f}}, x, 0);
    const double r_link = reduction_db({{"peak_reduction", 100.0f}, {"link", 1.0f}}, x, 1);
    const double l_free = reduction_db({{"peak_reduction", 100.0f}, {"link", 0.0f}}, x, 0);
    const double r_free = reduction_db({{"peak_reduction", 100.0f}, {"link", 0.0f}}, x, 1);
    expect(l_link > 1.0, "linked: the loud channel is reduced (" + num(l_link) + " dB)");
    expect(std::fabs(l_link - r_link) < 0.5, "linked: one cell, both channels the same reduction (" + num(l_link) + " / " + num(r_link) + ")");
    expect(l_free - r_free > 3.0, "unlinked: the quiet channel is reduced much less (" + num(l_free) + " / " + num(r_free) + ")");
}

void quality_latency() {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        auto eco = make({{"quality", 0.0f}}, 2, fs);
        expect(eco->latency() == 0, "eco: zero latency at the default");
        std::uint32_t lat[2] = {0, 0};
        for (int q = 1; q <= 2; ++q) {
            auto p = make({{"quality", static_cast<float>(q)}}, 2, fs);
            lat[q - 1] = p->latency();
            expect(p->latency() > 0, std::string("quality ") + std::to_string(q) + " reports its latency at " + num(fs));
            // The dry is delayed by exactly that: mix 0 is the input, late.
            auto d = make({{"quality", static_cast<float>(q)}, {"mix", 0.0f}}, 1, fs);
            const Chans x = m::noise(fs, -12.0, 0.2, 5, 1);
            const Chans y = run(*d, x);
            double worst = 0.0;
            for (std::size_t i = d->latency(); i < x[0].size(); ++i)
                worst = std::fmax(worst, std::fabs(static_cast<double>(y[0][i]) - x[0][i - d->latency()]));
            expect(worst < 1e-6, "mix 0 is the input delayed by the latency at quality " + std::to_string(q));
        }
        expect(lat[1] >= lat[0], "high reports at least standard's latency");
    }
}

void mono_layout() {
    const Chans x1 = m::noise(kFs, -9.0, 1.0, 9, 1);
    Chans x2 = {x1[0], x1[0]};
    auto mono = make({{"peak_reduction", 85.0f}, {"gain", 3.0f}}, 1);
    auto st = make({{"peak_reduction", 85.0f}, {"gain", 3.0f}}, 2);
    const Chans ym = run(*mono, x1), ys = run(*st, x2);
    expect(mono->latency() == st->latency(), "mono and stereo report the same latency");
    expect(max_abs_diff(ym[0], ys[0]) < 1e-6, "mono is the stereo left of a dual-mono signal");
}

// setupProcessing() on a running instance re-prepares it at the host's new
// rate and block size; it must then sound as one prepared so from the start
// (native_format_setup_vst3_as2a), whatever it had processed before.
void reprepare_is_a_fresh_instance() {
    for (std::uint32_t chs : {1u, 2u}) {
        for (int q = 0; q <= 1; ++q) {
            const Params set = {{"quality", static_cast<float>(q)}, {"gain", 4.0f}};
            auto again = make(set, chs, 48000.0, 256);
            run(*again, m::noise(48000.0, -6.0, 0.5, 11, chs), 256);
            expect(again->prepare(44100.0, 128, chs), "re-prepare at 44.1 kHz");
            auto fresh = make(set, chs, 44100.0, 128);
            const Chans quiet = m::noise(44100.0, -60.0, 0.3, 12, chs);
            const Chans ya = run(*again, quiet, 128), yb = run(*fresh, quiet, 128);
            for (std::uint32_t c = 0; c < chs; ++c) {
                const double d = max_abs_diff(ya[c], yb[c]);
                expect(d == 0.0, "re-prepared equals fresh: " + std::to_string(chs) + " ch, quality " +
                                     std::to_string(q) + ", ch " + std::to_string(c) + " (" + num(d) + ")");
            }
        }
    }
}

}  // namespace

int main() {
    descriptor_and_table();
    state_round_trip();
    bypass_and_mix();
    link_against_unlinked();
    quality_latency();
    mono_layout();
    reprepare_is_a_fresh_instance();
    if (failures() == 0) std::printf("native_as2a_params: all checks passed\n");
    return failures() == 0 ? 0 : 1;
}

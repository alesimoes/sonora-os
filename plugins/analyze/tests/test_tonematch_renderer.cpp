// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tonematch ChainRenderer (ADR-0309 §4) against the real native
// processors: parameter ids exist (the profile and the seed cannot drift from
// a descriptor), latency is compensated exactly at every oversampling
// setting and rate, a reused stage renders bit-identically to a fresh one,
// bad ids and files are refused with a message, and a chain with no steps on
// the track is the DI.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "sonora/native/amp.h"
#include "sonora/native/cab.h"
#include "sonora/native/eq.h"
#include "sonora/native/saturator.h"
#include "tonematch_pipeline.h"
#include "tonematch_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace tmt = sonora::analyze::tonematch;
namespace nat = sonora::native;

namespace {

bool has_param(const nat::Descriptor& d, const std::string& id) {
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (id == d.params[i].id) return true;
    return false;
}

const nat::Descriptor& descriptor_of(const std::string& plugin) {
    static auto eq = nat::make_eq();
    static auto sat = nat::make_saturator();
    static auto cab = nat::make_cab();
    static auto amp = nat::make_amp();
    if (plugin == "eq") return eq->descriptor();
    if (plugin == "saturator") return sat->descriptor();
    if (plugin == "cab") return cab->descriptor();
    return amp->descriptor();
}

// The profile's searchable ids, the seed's ids and the cab's: all must be real.
void test_parameter_ids_exist() {
    const InstrumentProfile p = guitar_profile();
    for (const auto& sp : p.params) {
        check(has_param(descriptor_of(sp.plugin_id), sp.param_id), "the profile's " + sp.plugin_id + "." + sp.param_id + " exists");
        // The profile's range is the descriptor's own (ADR-0309 §3).
        const nat::Descriptor& d = descriptor_of(sp.plugin_id);
        for (std::uint32_t i = 0; i < d.param_count; ++i)
            if (sp.param_id == d.params[i].id && sp.param_id.rfind("bell", 0) != 0 && sp.param_id != "tone")
                check(std::fabs(sp.min - d.params[i].min) < 1e-6 && std::fabs(sp.max - d.params[i].max) < 1e-6,
                      "the profile's range of " + sp.param_id + " is the descriptor's");
    }
    for (const auto& s : tmt::guitar_seed_chain(p).steps)
        for (const auto& q : s.params) check(has_param(descriptor_of(s.plugin_id), q.id), "the seed's " + s.plugin_id + "." + q.id + " exists");
    // The cab has no searchable parameter; its ids are these, the IR is a file.
    for (const char* id : {"output", "mix", "trim", "normalise"}) check(has_param(descriptor_of("cab"), id), std::string("cab.") + id);
    for (const char* id : {"input", "output", "mix", "normalise"}) check(has_param(descriptor_of("amp"), id), std::string("amp.") + id);
}

MonoBuffer impulse(std::size_t n, std::size_t at, double rate, float amp = 0.01f) {
    MonoBuffer b;
    b.sample_rate = rate;
    b.samples.assign(n, 0.0f);
    b.samples[at] = amp;
    return b;
}

std::size_t peak_index(const std::vector<float>& x) {
    std::size_t k = 0;
    for (std::size_t i = 0; i < x.size(); ++i)
        if (std::fabs(x[i]) > std::fabs(x[k])) k = i;
    return k;
}

// Measured latency equals reported latency, so out[i] lines up with di[i]:
// a small impulse comes out where it went in, for every oversampling choice
// of the saturator and the EQ's matched mode, at three rates.
void test_latency_compensated() {
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        const MonoBuffer in = impulse(4096, 1000, rate);
        for (double quality : {0.0, 1.0, 2.0, 3.0}) {
            MonoBuffer out;
            check(render_through(chain_of({step("saturator", {{"quality", quality}, {"drive", 0.0}})}), in, out), "render saturator");
            check(out.samples.size() == in.samples.size(), "same length as the DI");
            check(peak_index(out.samples) == 1000, "saturator quality " + std::to_string(int(quality)) + " at " +
                                                      std::to_string(int(rate)) + " Hz: the impulse stays at 1000, got " +
                                                      std::to_string(peak_index(out.samples)));
        }
        MonoBuffer out;
        check(render_through(chain_of({step("eq", {{"mode", 1.0}, {"bell1_gain", 3.0}})}), in, out), "render matched eq");
        check(peak_index(out.samples) == 1000, "analog-matched EQ (2x) is latency-compensated at " + std::to_string(int(rate)));
    }
}

// A stage kept between renders (the search renders hundreds of times) must
// sound exactly like a fresh instance, whatever it rendered before.
void test_reuse_is_bit_identical() {
    const MonoBuffer in = synth_di(4.0);
    const ChainProposal a = chain_of({step("eq", {{"bell1_gain", 4.0}}), step("saturator", {{"drive", 20.0}, {"shape", 2.0}, {"quality", 1.0}})});
    const ChainProposal b = chain_of({step("eq", {{"bell3_freq", 2000.0}, {"bell3_gain", -6.0}}), step("saturator", {{"drive", 6.0}, {"shape", 1.0}, {"quality", 1.0}})});
    tmt::NativeChainRenderer reused;
    MonoBuffer first, second, fresh;
    check(render_through(a, in, first, &reused) && render_through(b, in, second, &reused), "renders");
    check(render_through(b, in, fresh), "fresh render");
    check(second.samples == fresh.samples, "a reused stage renders bit-identically to a fresh one");
    MonoBuffer again;
    check(render_through(b, in, again, &reused) && again.samples == second.samples, "same chain twice, same bytes");
    check(reused.prepares() >= 2, "stages were prepared");
    // Back to the first chain: a reconfiguring value is the same, so no stage is prepared again.
    const int before = reused.prepares();
    MonoBuffer back;
    check(render_through(a, in, back, &reused) && back.samples == first.samples, "going back to the first chain gives the first bytes");
    check(reused.prepares() == before, "no stage was prepared again for a parameter that does not reconfigure");
}

void test_refusals() {
    tmt::NativeChainRenderer r;
    MonoBuffer out;
    std::string err;
    const MonoBuffer in = impulse(1024, 10, 48000.0);
    check(!r.render(chain_of({step("saturator", {{"no_such", 1.0}})}), in, out, err) && err.find("no parameter 'no_such'") != std::string::npos,
          "an unknown parameter id is named");
    check(!r.render(chain_of({step("tuner", {})}), in, out, err) && err.find("tuner") != std::string::npos, "a non-chain plugin is named");
    ProposalStep cab = step("cab", {});
    cab.ir_id = "missing";
    check(!r.render(chain_of({cab}), in, out, err) && err.find("missing") != std::string::npos, "an IR with no file is named");
    ProposalStep head_off = step("amp", {{"head_on", 0.0}, {"cab_box", 1.0}});
    head_off.ir_id = "missing";
    check(!r.render(chain_of({head_off}), in, out, err) && err.find("missing") != std::string::npos,
          "a head-off amp's IR with no file is named");
    // The cabinet step is AS Amp: head off, its built-in response filters.
    check(r.render(chain_of({step("amp", {{"head_on", 0.0}, {"cab_box", 1.0}})}), in, out, err) &&
              out.samples != in.samples,
          "the head-off amp renders its cabinet: " + err);
    ProposalStep amp = step("amp", {});
    amp.capture_id = "missing";
    check(!r.render(chain_of({amp}), in, out, err) && err.find("missing") != std::string::npos, "a capture with no file is named");
    MonoBuffer empty;
    check(!r.render(chain_of({step("eq", {})}), empty, out, err), "an empty DI is refused");
    // No capture: the amp slot passes the DI (compensated), the aux steps are not part of the render.
    ProposalStep aux = step("saturator", {{"drive", 30.0}});
    aux.target = StepTarget::NewAux;
    MonoBuffer o2;
    check(r.render(chain_of({step("amp", {}), aux}), in, o2, err), "amp without a capture and an aux step render: " + err);
    check(peak_index(o2.samples) == 10, "the amp with no capture keeps the DI's timing");
}

}  // namespace

int main() {
    test_parameter_ids_exist();
    test_latency_compensated();
    test_reuse_is_bit_identical();
    test_refusals();
    if (failures()) {
        std::fprintf(stderr, "%d check(s) failed\n", failures());
        return 1;
    }
    std::puts("tonematch renderer: all checks passed");
    return 0;
}

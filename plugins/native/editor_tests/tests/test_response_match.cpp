// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0272, slice B: the analytic response each native processor hands its
// editor must be the response the processor measures. For each of the ten
// (eq, passiveeq, compressor, fet, opto, varimu, mixbus, gate, deesser,
// limiter) this renders the real processor through the measurement harness
// and compares:
//   - Frequency models: the magnitude of an impulse response at twelve
//     frequencies from 20 Hz to 20 kHz against ResponseModel::frequency();
//   - Transfer models: the steady level out against the level in, with a
//     constant-envelope signal (a 1 kHz square, so the rectified key is
//     constant and the detector is not asked to follow a ripple) or, for
//     the circuit models whose side chain is a filter (fet, opto, deesser),
//     a tone, against ResponseModel::transfer().
// Each must agree within kToleranceDb (0.5 dB, the plan's bar). The report
// prints every point, so a drift shows its size, not just a failure.
//
//   native_response_match            check, quietly unless something fails
//   native_response_match --verbose  print every point
//   native_response_match --fet-table  print the FET's measured reduction per
//                                      button (the data kLaws in
//                                      fet_response.cpp is fitted to)
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/channel.h"
#include "sonora/native/compressor.h"
#include "sonora/native/deesser.h"
#include "sonora/native/eq.h"
#include "sonora/native/fet.h"
#include "sonora/native/gate.h"
#include "sonora/native/limiter.h"
#include "sonora/native/mixbus.h"
#include "sonora/native/opto.h"
#include "sonora/native/air.h"
#include "sonora/native/passiveeq.h"
#include "sonora/native/stepped_eq.h"
#include "sonora/native/punch.h"
#include "sonora/native/console_eq.h"
#include "sonora/native/varimu.h"

using namespace sonora;
using namespace sonora::native;
using namespace sonora::measure;

namespace {

constexpr double kToleranceDb = 0.5;
int failures = 0;
double worst_db = 0.0;
// The largest difference in a case with a stated, wider tolerance.
double worst_known_db = 0.0;
bool verbose = false;

struct Setting {
    const char* id;
    float value;
};
using Make = std::function<std::unique_ptr<Processor>()>;

std::unique_ptr<Processor> make(const Make& f, const std::vector<Setting>& settings, double fs) {
    auto p = f();
    for (const Setting& s : settings) set(*p, s.id, s.value);
    if (!p->prepare(fs, 128, 2)) {
        std::fprintf(stderr, "prepare failed\n");
        std::exit(2);
    }
    return p;
}

// The parameter values as the host's control thread holds them.
std::vector<float> values_of(const Processor& p) {
    std::vector<float> v(p.descriptor().param_count);
    for (std::uint32_t i = 0; i < v.size(); ++i) v[i] = p.param(i);
    return v;
}

void report(const char* what, double at, double model, double measured, double tol = kToleranceDb) {
    const double d = std::fabs(model - measured);
    if (tol == kToleranceDb && d > worst_db) worst_db = d;
    if (tol != kToleranceDb && d > worst_known_db) worst_known_db = d;
    const bool bad = !(d <= tol);
    if (bad) ++failures;
    if (bad || verbose)
        std::printf("%s %-34s at %9.2f: model %8.2f measured %8.2f diff %5.2f dB\n", bad ? "FAIL" : "  ok", what,
                    at, model, measured, d);
}

// ---- frequency ----------------------------------------------------------------

void frequency_case(const char* name, const Make& f, const std::vector<Setting>& settings, double fs) {
    auto p = make(f, settings, fs);
    const auto len = static_cast<std::size_t>(2.0 * fs);
    Chans in(2, std::vector<float>(len, 0.0f));
    in[0][0] = in[1][0] = 1.0f;
    const Chans out = render(*p, in);
    static const float kHz[] = {20, 40, 80, 160, 315, 630, 1250, 2500, 5000, 10000, 16000, 20000};
    float db[12];
    const std::vector<float> v = values_of(*p);
    p->response()->frequency(ParamSnapshot{v.data(), static_cast<std::uint32_t>(v.size())}, fs, kHz, db, 12, -1);
    for (int i = 0; i < 12; ++i) report(name, kHz[i], db[i], response_db_deg(out[0], kHz[i], fs).first);
}

void frequency_cases() {
    frequency_case("eq analog 48k", make_eq,
                   {{"hpf_on", 1}, {"hpf_freq", 80}, {"hpf_slope", 3}, {"lpf_on", 1}, {"lpf_freq", 16000},
                    {"lpf_slope", 1}, {"low_shelf_gain", 6}, {"low_shelf_freq", 120}, {"high_shelf_gain", -4},
                    {"high_shelf_freq", 8000}, {"bell1_gain", 5}, {"bell1_freq", 250}, {"bell2_gain", -7},
                    {"bell2_freq", 1000}, {"bell2_q", 4}, {"bell3_gain", 9}, {"bell3_freq", 3500},
                    {"bell4_gain", 3}, {"bell4_freq", 12000}, {"output", 1.5f}},
                   48000.0);
    frequency_case("eq zero-latency 44.1k", make_eq,
                   {{"mode", 0}, {"bell1_gain", 8}, {"bell1_freq", 100}, {"bell1_q", 2}, {"bell2_gain", -6},
                    {"bell2_freq", 2000}, {"bell3_gain", 4}, {"bell3_freq", 6000}, {"hpf_on", 1}, {"hpf_slope", 5}},
                   44100.0);
    frequency_case("eq band types 48k", make_eq,
                   {{"mode", 1}, {"bell1_type", 1}, {"bell1_gain", 6}, {"bell1_freq", 300}, {"bell1_q", 6},
                    {"bell2_type", 2}, {"bell2_gain", -5}, {"bell2_freq", 4000}, {"low_shelf_type", 0},
                    {"low_shelf_gain", 7}, {"low_shelf_freq", 100}, {"high_shelf_type", 3}, {"high_shelf_freq", 13000}},
                   48000.0);
    frequency_case("stepped_eq 48k", make_stepped_eq,
                   {{"low_gain", 8}, {"lowmid_gain", -6}, {"highmid_gain", 12}, {"high_gain", 5}, {"output", -2}},
                   48000.0);
    frequency_case("stepped_eq peaks 96k", make_stepped_eq,
                   {{"low_shape", 1}, {"low_gain", 9}, {"low_q", 4}, {"high_shape", 1}, {"high_gain", -9},
                    {"high_q", 1}, {"high_freq", 4}},
                   96000.0);
    frequency_case("air", make_air,
                   {{"g40", 8}, {"g650", -4}, {"g2k5", 6}, {"g_air", 12}, {"air_freq", 5}, {"output", -1}}, 48000.0);
    frequency_case("air manual Q 44.1k", make_air,
                   {{"g160", 9}, {"low_q_law", 1}, {"low_q", 2}, {"g_air", 9}, {"air_freq", 4}}, 44100.0);
    frequency_case("console_eq", make_console_eq,
                   {{"hpf_freq", 2}, {"hpf_q", 1.8f}, {"low_freq", 3}, {"low_gain", 9}, {"low_q", 1.6f},
                    {"mid_freq", 4}, {"mid_gain", -8}, {"mid_q", 2}, {"high_gain", 6}, {"high_freq", 3},
                    {"output", -1}},
                   48000.0);
    frequency_case("console_eq bells 44.1k", make_console_eq,
                   {{"low_freq", 2}, {"low_bell", 1}, {"low_gain", -10}, {"high_bell", 1}, {"high_gain", 10},
                    {"high_freq", 0}},
                   44100.0);
    frequency_case("passiveeq", make_passiveeq,
                   {{"lf_boost", 8}, {"lf_atten", 6}, {"lf_freq", 2}, {"hf_boost", 7}, {"hf_q", 1.5f},
                    {"hf_freq", 3}, {"hf_atten", 9}, {"hf_atten_freq", 1}, {"output", -1}},
                   48000.0);
    frequency_case("passiveeq mid rack", make_passiveeq,
                   {{"lf_boost", 6}, {"lf_freq", 2}, {"mid_lo_boost", 8}, {"mid_lo_freq", 1}, {"mid_dip", 10},
                    {"mid_dip_freq", 4}, {"mid_hi_boost", 7}, {"mid_hi_freq", 3}},
                   48000.0);
    frequency_case("passiveeq mid rack out", make_passiveeq,
                   {{"hf_boost", 6}, {"hf_freq", 3}, {"mid_in", 0}, {"mid_lo_boost", 8}, {"mid_dip", 10}}, 48000.0);
    frequency_case("passiveeq 96k", make_passiveeq,
                   {{"lf_boost", 12}, {"lf_freq", 3}, {"hf_boost", 10}, {"hf_freq", 6}, {"hf_atten", 5},
                    {"hf_atten_freq", 2}},
                   96000.0);
}

// ---- transfer -----------------------------------------------------------------

enum class Sig { Square, Sine };

struct TransferCase {
    const char* name;
    Make factory;
    std::vector<Setting> settings;
    Sig sig;
    double hz;
    double seconds;       // before the measured tail
    bool peak;            // measure the peak, not the RMS (the limiter)
    std::vector<double> levels;
    // kToleranceDb unless the model has a known limit the case documents.
    double tol = kToleranceDb;
};

Chans tone(Sig sig, double fs, double hz, double dbfs, double seconds) {
    Chans x = sine(fs, hz, dbfs, seconds);
    if (sig == Sig::Sine) return x;
    const float amp = static_cast<float>(std::pow(10.0, dbfs / 20.0));
    for (auto& ch : x)
        for (float& s : ch) s = s >= 0.0f ? amp : -amp;
    return x;
}

// The level change in dB of the last 0.4 s.
double measured_gain_db(Processor& p, const TransferCase& c, double level) {
    constexpr double kFs = 48000.0;
    const double seconds = c.seconds + 0.4;
    const Chans in = tone(c.sig, kFs, c.hz, level, seconds);
    const Chans out = render(p, in);
    const auto from = static_cast<std::size_t>(c.seconds * kFs);
    const double a = c.peak ? peak(in[0], from) : rms(in[0], from);
    const double b = c.peak ? peak(out[0], from) : rms(out[0], from);
    return to_db(b) - to_db(a);
}

void transfer_case(const TransferCase& c) {
    std::vector<float> in_db(c.levels.begin(), c.levels.end());
    std::vector<float> model(in_db.size());
    {
        auto p = make(c.factory, c.settings, 48000.0);
        const std::vector<float> v = values_of(*p);
        p->response()->transfer(ParamSnapshot{v.data(), static_cast<std::uint32_t>(v.size())}, in_db.data(),
                                model.data(), static_cast<std::uint32_t>(in_db.size()));
    }
    for (std::size_t i = 0; i < in_db.size(); ++i) {
        // A fresh processor per level: each level starts from rest, so the
        // settled value is the one the detector reaches from silence.
        auto p = make(c.factory, c.settings, 48000.0);
        const double out = c.levels[i] + measured_gain_db(*p, c, c.levels[i]);
        report(c.name, c.levels[i], model[i], out, c.tol);
    }
}

void transfer_cases() {
    const std::vector<double> mid = {-50, -34, -30, -26, -18, -6, 0};
    transfer_case({"compressor peak", make_compressor,
                   {{"threshold", -30}, {"ratio", 4}, {"knee", 6}, {"attack", 5}, {"release", 100}},
                   Sig::Square, 1000.0, 1.5, false, mid});
    // Auto make-up is measured on the programme (level_match.h) and is not a
    // function of the level in, so the curve is drawn, and held, without it.
    transfer_case({"compressor rms makeup mix", make_compressor,
                   {{"threshold", -24}, {"ratio", 8}, {"knee", 0}, {"detector", 1}, {"mix", 70},
                    {"makeup", 2}, {"attack", 5}, {"release", 100}},
                   Sig::Square, 1000.0, 1.5, false, {-40, -26, -20, -12, -4}});
    transfer_case({"limiter", make_limiter, {{"input", 6}, {"ceiling", -3}, {"release", 50}}, Sig::Sine, 1000.0, 1.0,
                   true, {-30, -12, -9, -6, 0}});
    transfer_case({"gate", make_gate,
                   {{"mode", 0}, {"threshold", -40}, {"range", -60}, {"attack", 1}, {"release", 20}, {"hold", 5}},
                   Sig::Square, 1000.0, 1.0, false, {-60, -50, -45, -36, -30}});
    transfer_case({"expander", make_gate,
                   {{"mode", 1}, {"threshold", -40}, {"ratio", 3}, {"knee", 6}, {"range", -45}, {"attack", 1},
                    {"release", 20}},
                   Sig::Square, 1000.0, 1.0, false, {-70, -55, -46, -40, -34, -20}});
    transfer_case({"deesser band", make_deesser,
                   {{"threshold", -30}, {"ratio", 4}, {"knee", 6}, {"range", 12}, {"frequency", 6500}, {"attack", 1},
                    {"release", 60}},
                   Sig::Sine, 6500.0, 1.0, false, {-50, -36, -30, -24, -12, -6}});
    transfer_case({"deesser wide output", make_deesser,
                   {{"mode", 1}, {"threshold", -36}, {"ratio", 8}, {"knee", 0}, {"range", 30}, {"frequency", 8000},
                    {"output", 2}, {"attack", 1}, {"release", 60}},
                   Sig::Sine, 8000.0, 1.0, false, {-50, -40, -30, -20, -10}});
    transfer_case({"mixbus", make_mixbus,
                   {{"threshold", -20}, {"ratio", 2}, {"knee", 3}, {"makeup", 2}, {"mix", 80}, {"attack", 10},
                    {"release", 300}},
                   Sig::Square, 1000.0, 2.5, false, {-40, -24, -20, -12, -4}});
    transfer_case({"varimu", make_varimu, {{"input", 6}, {"threshold", -20}, {"output", 3}, {"quality", 0}},
                   Sig::Square, 1000.0, 1.5, false, {-50, -30, -20, -10, 0}});
    transfer_case({"varimu mix", make_varimu, {{"input", 0}, {"threshold", -30}, {"mix", 60}, {"quality", 0}},
                   Sig::Square, 1000.0, 1.5, false, {-40, -30, -20, -10}});
    // The circuit models settle in seconds (the cell's traps, the FET's
    // slowest releases), as tests/suite.cpp's steady figures do.
    transfer_case({"opto compress", make_opto, {{"peak_reduction", 70}, {"quality", 0}}, Sig::Sine, 1000.0, 14.0,
                   false, {-50, -36, -24, -12}});
    transfer_case({"opto limit", make_opto, {{"peak_reduction", 100}, {"mode", 1}, {"gain", 6}, {"quality", 0}},
                   Sig::Sine, 1000.0, 14.0, false, {-50, -36, -24, -12}});
    for (int r = 0; r < 5; ++r) {
        static std::string names[5];
        names[r] = "fet button " + std::to_string(r);
        transfer_case({names[r].c_str(), make_fet, {{"ratio", float(r)}, {"quality", 0}}, Sig::Sine, 1000.0, 6.0,
                       false, {-50, -38, -30, -22, -14, -6}});
    }
    // KNOWN LIMIT: the settled reduction moves with the release control (the
    // rectifier's charge against the leak): on button 1 about 1.1 dB at the
    // two ends of its range, on button 0 up to 2.2 dB at 1150 ms; the attack
    // control moves it by under 0.15 dB. The table is at the default release,
    // 250 ms, where it holds the 0.5 dB bar. These cases pin the size of the
    // limit (2.5 dB) so it cannot grow unseen; a release term in the model
    // is the follow-up.
    transfer_case({"fet fast release (limit)", make_fet,
                   {{"ratio", 1}, {"attack", 0.11f}, {"release", 60}, {"quality", 0}}, Sig::Sine, 1000.0, 6.0, false,
                   {-30, -22, -14, -6}, 2.5});
    transfer_case({"fet slow release (limit)", make_fet,
                   {{"ratio", 1}, {"attack", 5.5f}, {"release", 1150}, {"quality", 0}}, Sig::Sine, 1000.0, 8.0, false,
                   {-30, -22, -14, -6}, 2.5});
    transfer_case({"fet button 0 slow release (limit)", make_fet,
                   {{"ratio", 0}, {"release", 1150}, {"quality", 0}}, Sig::Sine, 1000.0, 8.0, false,
                   {-22, -14, -6}, 2.5});
    transfer_case({"fet input+output", make_fet, {{"ratio", 1}, {"input", 8}, {"output", -3}, {"mix", 80}, {"quality", 0}},
                   Sig::Sine, 1000.0, 6.0, false, {-40, -30, -18, -6}});
}

// The FET's measured reduction per button, at the default timing: the data
// kLaws in fet_response.cpp is fitted to.
void fet_table() {
    for (int r = 0; r < 5; ++r) {
        for (int l = -60; l <= 0; l += 3) {
            TransferCase c{"fet", make_fet, {{"ratio", float(r)}, {"quality", 0}}, Sig::Sine, 1000.0, 6.0, false, {}};
            auto p = make(c.factory, c.settings, 48000.0);
            std::printf("fet %d %d %.3f\n", r, l, -measured_gain_db(*p, c, l));
        }
    }
}

// The FET's settled reduction against its attack and release, at three
// levels on three buttons: how far the controls move the table.
void fet_timing() {
    for (int r : {0, 1, 3}) {
        for (float att : {0.11f, 0.5f, 5.5f}) {
            for (float rel : {60.0f, 250.0f, 1150.0f}) {
                for (int l : {-18, -10, -4}) {
                    TransferCase c{"fet", make_fet,
                                   {{"ratio", float(r)}, {"attack", att}, {"release", rel}, {"quality", 0}},
                                   Sig::Sine, 1000.0, 8.0, false, {}};
                    auto p = make(c.factory, c.settings, 48000.0);
                    std::printf("fet %d %.2f %.0f %d %.3f\n", r, att, rel, l, -measured_gain_db(*p, c, l));
                }
            }
        }
    }
}

// ---- drag handles -------------------------------------------------------------

void nodes_name_real_parameters() {
    struct Entry {
        const char* name;
        Make factory;
    };
    const Entry all[] = {{"eq", make_eq},           {"passiveeq", make_passiveeq}, {"compressor", make_compressor},
                         {"stepped_eq", make_stepped_eq},
                         {"console_eq", make_console_eq},
                         {"channel", make_channel},
                         {"fet", make_fet},         {"opto", make_opto},           {"varimu", make_varimu},
                         {"mixbus", make_mixbus},   {"gate", make_gate},           {"deesser", make_deesser},
                         {"limiter", make_limiter}, {"punch", make_punch}, {"air", make_air}};
    for (const Entry& e : all) {
        auto p = e.factory();
        const ResponseModel* m = p->response();
        if (m == nullptr || m->kind() == ResponseKind::None) {
            std::printf("FAIL %s: no response model\n", e.name);
            ++failures;
            continue;
        }
        const std::uint32_t count = p->descriptor().param_count;
        const std::vector<float> v = values_of(*p);
        GraphNode nodes[16];
        const std::uint32_t n = m->nodes(ParamSnapshot{v.data(), count}, nodes, 16);
        for (std::uint32_t i = 0; i < n; ++i) {
            const GraphNode& g = nodes[i];
            const auto ok = [&](std::int32_t idx) { return idx == -1 || (idx >= 0 && std::uint32_t(idx) < count); };
            if (!ok(g.x_param) || !ok(g.y_param) || !ok(g.wheel_param) || !ok(g.bypass_param) ||
                !std::isfinite(g.x) || !std::isfinite(g.y)) {
                std::printf("FAIL %s: node %u names a missing parameter\n", e.name, i);
                ++failures;
            }
        }
        // Frequency models say how many bands they show; every one has a curve.
        if (m->kind() == ResponseKind::Frequency && m->bands(ParamSnapshot{v.data(), count}) != n) {
            std::printf("FAIL %s: %u nodes for %u bands\n", e.name, n, m->bands(ParamSnapshot{v.data(), count}));
            ++failures;
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    bool table = false, timing = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--verbose") == 0) verbose = true;
        if (std::strcmp(argv[i], "--fet-table") == 0) table = true;
        if (std::strcmp(argv[i], "--fet-timing") == 0) timing = true;
    }
    if (timing) {
        fet_timing();
        return EXIT_SUCCESS;
    }
    if (table) {
        fet_table();
        return EXIT_SUCCESS;
    }
    frequency_cases();
    transfer_cases();
    nodes_name_real_parameters();
    std::printf("native response match: worst %.2f dB (bar %.2f); known limit (fet release) %.2f dB, %d failures\n",
                worst_db, kToleranceDb, worst_known_db, failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

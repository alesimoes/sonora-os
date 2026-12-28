// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger's contract (ADR-0400): the ids and ranges sessions will
// save, the latency it reports and really has in both timings, the budget
// that lets a sample land on its hit, and the kit slot: with no kit, a good
// one or a refused one the track passes untouched.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "sonora/drumkit/fakes.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/native/drumtrigger.h"

#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

using namespace sonora::native;
namespace dt = sonora::native::drumtrigger;
namespace dk = sonora::drumkit;

namespace {

void table() {
    const struct {
        const char* id;
        float min, max, def;
    } want[] = {
        {"bypass", 0, 1, 0},        {"drum", 0, 4, 0},       {"threshold", -60, 0, -24}, {"reject", 0, 100, 50},
        {"retrigger", 10, 200, 35}, {"key_mode", 0, 2, 0},   {"dynamics", 0, 100, 60},   {"ref_level", -40, 0, -10},
        {"mix", 0, 100, 100},       {"offset", -5, 5, 0},    {"polarity", 0, 1, 0},      {"tune", -12, 12, 0},
        {"length", 20, 1000, 1000}, {"level", -24, 12, 0},   {"timing", 0, 1, 1},        {"listen", 0, 3, 0},
    };
    const Descriptor& d = dt::descriptor();
    CHECK(std::strcmp(d.id, "org.sonora.drumtrigger") == 0 && std::strcmp(d.name, "AS Drum Trigger") == 0);
    CHECK(d.sidechain && d.min_channels == 1 && d.max_channels == 2);
    CHECK(d.param_count == sizeof want / sizeof want[0] && d.param_count == dt::kParamCount);
    for (std::uint32_t i = 0; i < d.param_count; ++i) {
        const ParamInfo& p = d.params[i];
        CHECK(std::strcmp(p.id, want[i].id) == 0);
        CHECK(p.min == want[i].min && p.max == want[i].max && p.def == want[i].def);
    }
    // Sessions save the number: it is drumkit::Drum, and a drum is only added.
    const char* const drums[] = {"kick", "snare", "high tom", "mid tom", "floor tom"};
    CHECK(d.params[dt::kDrum].choice_count == dk::kDrumCount);
    for (std::uint32_t i = 0; i < dk::kDrumCount; ++i) CHECK(std::strcmp(d.params[dt::kDrum].choices[i], drums[i]) == 0);
    CHECK(d.params[dt::kTiming].reconfigures && d.params[dt::kTune].reconfigures);

    const auto p = make_drumtrigger();
    const UiHints* ui = p->ui_hints();
    CHECK(ui != nullptr && ui->meter_count == dt::kMeterCount && ui->meter_count <= 8);
    CHECK(std::strcmp(ui->meters[dt::kMeterHitKind].id, "hit_kind") == 0);
    CHECK(std::strcmp(ui->meters[dt::kMeterOut].id, "out") == 0);
}

// The look-ahead covers the worst case, or a sample cannot land on its hit.
void budget() {
    CHECK(dt::kSampleLeadMs == dk::kMaxLeadMs);
    CHECK(dk::kMaxLeadFrames == static_cast<float>(dk::kMaxLeadMs * 1e-3 * dk::kKitRate));
    for (double fs : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0}) {
        const double need = 1e-3 * fs * (dt::kDecidePreMs + dt::kDecidePostMs + dk::kMaxLeadMs + dt::kMaxOffsetMs);
        const std::uint32_t have = dt::aligned_latency(fs);
        CHECK(have >= need - 1e-6 && have < need + 1.0);
    }
}

std::vector<std::vector<float>> run(Processor& p, const std::vector<std::vector<float>>& x, std::uint32_t block) {
    std::vector<std::vector<float>> y(x.size(), std::vector<float>(x[0].size()));
    std::vector<const float*> in(x.size());
    std::vector<float*> out(x.size());
    for (std::size_t at = 0; at < x[0].size(); at += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, x[0].size() - at));
        for (std::size_t c = 0; c < x.size(); ++c) {
            in[c] = x[c].data() + at;
            out[c] = y[c].data() + at;
        }
        const AudioBuffers io = {in.data(), out.data(), nullptr, static_cast<std::uint32_t>(x.size()), 0, n};
        p.process(io, nullptr, 0, Transport());
    }
    return y;
}

void passes_dry(Processor& p, std::uint32_t channels, const char* what) {
    std::vector<std::vector<float>> x(channels, std::vector<float>(9000));
    std::uint32_t noise = 1;
    for (auto& c : x) {
        for (float& v : c) {
            noise = noise * 1664525u + 1013904223u;
            v = static_cast<float>(static_cast<double>(noise >> 8) / 16777216.0 - 0.5);
        }
    }
    p.reset();
    const auto y = run(p, x, 128);
    const std::uint32_t late = p.latency();
    for (std::uint32_t c = 0; c < channels; ++c) {
        for (std::size_t i = 0; i < y[c].size(); ++i) {
            if (y[c][i] != (i < late ? 0.0f : x[c][i - late])) {
                std::printf("FAIL %s: channel %u sample %zu is not the input %u samples earlier\n", what, c, i, late);
                std::exit(1);
            }
        }
    }
}

void latency_is_real() {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        for (std::uint32_t ch : {1u, 2u}) {
            auto p = make_drumtrigger();
            CHECK(p->prepare(fs, 512, ch));
            CHECK(p->latency() == dt::aligned_latency(fs));  // as a new insert comes
            passes_dry(*p, ch, "aligned");
            CHECK(p->set_param(dt::kTiming, 0.0f));
            CHECK(p->prepare(fs, 512, ch));
            CHECK(p->latency() == 0);
            passes_dry(*p, ch, "live");
        }
    }
}

void kit_slot() {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "sonora_drumtrigger_contract";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::string good = (dir / "good.askit").string(), bad = (dir / "bad.askit").string();
    std::string error;
    CHECK(dk::write_kit(good, dk::fake_kit(), error));
    std::ofstream(bad) << "not a kit";

    auto p = make_drumtrigger();
    CHECK(p->prepare(48000.0, 512, 2));
    FileSlots* files = p->files();
    CHECK(files != nullptr && files->slot_count() == 1);
    CHECK(std::strcmp(files->slot(0).id, "kit") == 0 && std::strcmp(files->slot(0).extensions, "askit") == 0);
    passes_dry(*p, 2, "no kit");
    CHECK(files->load(0, good, error) && files->path(0) == good);
    CHECK(p->latency() == dt::aligned_latency(48000.0));
    // Refused: a sentence, and the kit that was there stays.
    CHECK(!files->load(0, bad, error) && !error.empty() && files->path(0) == good);
    CHECK(files->load(0, "", error) && files->path(0).empty());
    CHECK(!files->load(0, bad, error));
    passes_dry(*p, 2, "a kit that does not load");
    CHECK(!files->load(1, good, error));
    std::filesystem::remove_all(dir);
}

}  // namespace

int main() {
    table();
    budget();
    latency_is_real();
    kit_slot();
    std::printf("native_drumtrigger_contract: ok\n");
    return 0;
}

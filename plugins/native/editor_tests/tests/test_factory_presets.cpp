// SPDX-License-Identifier: GPL-3.0-or-later
//
// The factory presets of the native plug-ins (ADR-0393), every
// plugins/native/<name>/presets.json against the processor it is for: the
// file parses and is for that processor; every id, and every id it keeps out
// of presets, is in the parameter table; every value is in range, on a step
// where there are steps, and is what the processor holds after it is set; no
// preset touches what no preset may; no two do the same; and no name is a
// maker's, a model's or an artist's (ADR-0011 section 5). A file found with
// no entry in the table below fails, so none goes unchecked.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>

#include "sonora/native/air.h"
#include "sonora/native/amp.h"
#include "sonora/native/bass_mono.h"
#include "sonora/native/cab.h"
#include "sonora/native/channel.h"
#include "sonora/native/chorus.h"
#include "sonora/native/clip.h"
#include "sonora/native/compressor.h"
#include "sonora/native/console_eq.h"
#include "sonora/native/deesser.h"
#include "sonora/native/dehum.h"
#include "sonora/native/delay.h"
#include "sonora/native/eq.h"
#include "sonora/native/exciter.h"
#include "sonora/native/fet.h"
#include "sonora/native/filter.h"
#include "sonora/native/gate.h"
#include "sonora/native/imager.h"
#include "sonora/native/limiter.h"
#include "sonora/native/mastering.h"
#include "sonora/native/micro_pitch.h"
#include "sonora/native/mixbus.h"
#include "sonora/native/multiband.h"
#include "sonora/native/opto.h"
#include "sonora/native/passiveeq.h"
#include "sonora/native/phaser.h"
#include "sonora/native/punch.h"
#include "sonora/native/reverb.h"
#include "sonora/native/root.h"
#include "sonora/native/rotary.h"
#include "sonora/native/spring.h"
#include "sonora/native/saturator.h"
#include "sonora/native/stepped_eq.h"
#include "sonora/native/stereo_lock.h"
#include "sonora/native/sub.h"
#include "sonora/native/tape.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/native/transformer.h"
#include "sonora/native/transient.h"
#include "sonora/native/tremolo.h"
#include "sonora/native/tube.h"
#include "sonora/native/tuner.h"
#include "sonora/native/utility.h"
#include "sonora/native/varimu.h"
#include "sonora/native/vocal_balance.h"
#include "sonora/native/vocal_rider.h"
#include "sonora/presets/param_preset.h"

namespace {

using namespace sonora::native;
using Make = std::function<std::unique_ptr<Processor>()>;

int failed = 0;

void expect(bool ok, const std::string& what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL %s\n", what.c_str());
    ++failed;
}

const std::map<std::string, Make> kProcessors = {
    {"air", [] { return make_air(); }},
    {"amp", [] { return make_amp_plugin(); }},
    {"bass_mono", [] { return make_bass_mono(); }},
    {"cab", [] { return make_cab_builtin(); }},
    {"channel", [] { return make_channel(); }},
    {"chorus", [] { return make_chorus(); }},
    {"clip", [] { return make_clip(); }},
    {"compressor", [] { return make_compressor(); }},
    {"console_eq", [] { return make_console_eq(); }},
    {"deesser", [] { return make_deesser(); }},
    {"dehum", [] { return make_dehum(); }},
    {"delay", [] { return make_delay(); }},
    {"eq", [] { return make_eq(); }},
    {"exciter", [] { return make_exciter(); }},
    {"fet", [] { return make_fet(); }},
    {"filter", [] { return make_filter(); }},
    {"gate", [] { return make_gate(); }},
    {"imager", [] { return make_imager(); }},
    {"limiter", [] { return make_limiter(); }},
    {"mastering", [] { return make_mastering(); }},
    {"micro_pitch", [] { return make_micro_pitch(); }},
    {"mixbus", [] { return make_mixbus(); }},
    {"multiband", [] { return make_multiband(); }},
    {"opto", [] { return make_opto(); }},
    {"passiveeq", [] { return make_passiveeq(); }},
    {"phaser", [] { return make_phaser(); }},
    {"punch", [] { return make_punch(); }},
    {"reverb", [] { return make_reverb(); }},
    {"root", [] { return make_root(); }},
    {"rotary", [] { return make_rotary(); }},
    {"saturator", [] { return make_saturator(); }},
    {"stepped_eq", [] { return make_stepped_eq(); }},
    {"spring", [] { return make_spring(); }},
    {"stereo_lock", [] { return make_stereo_lock(); }},
    {"sub", [] { return make_sub(); }},
    {"tape", [] { return make_tape(); }},
    {"tonaltrim", [] { return make_tonaltrim(); }},
    {"transformer", [] { return make_transformer(); }},
    {"transient", [] { return make_transient(); }},
    {"tremolo", [] { return make_tremolo(); }},
    {"tube", [] { return make_tube(); }},
    {"tuner", [] { return make_tuner(); }},
    {"utility", [] { return make_utility(); }},
    {"varimu", [] { return make_varimu(); }},
    {"vocal_balance", [] { return make_vocal_balance(); }},
    {"vocal_rider", [] { return make_vocal_rider(); }},
};

int index_of(const Descriptor& d, const std::string& id) {
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (id == d.params[i].id) return static_cast<int>(i);
    return -1;
}

// Whole words, any case. "AS-1176" is ours, a bare number is not.
bool names_a_brand(const std::string& text) {
    static const std::set<std::string> kBrands = {
        "pultec", "fairchild", "teletronix", "la-2a", "la2a", "1176", "urei", "neve", "ssl", "api", "ampex",
        "studer", "manley", "marshall", "fender", "hammond", "moog", "lexicon", "eventide", "waves",
        "neumann", "telefunken", "tascam", "revox", "vox", "mesa", "boogie", "peavey", "orange", "dbx"};
    std::string word;
    for (const char c : text + " ") {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-') {
            word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            continue;
        }
        if (kBrands.count(word) != 0) return true;
        word.clear();
    }
    return false;
}

void check_value(const Descriptor& d, const std::string& at, const std::string& id, float v) {
    const int i = index_of(d, id);
    expect(i >= 0, at + ": the processor has no parameter " + id);
    if (i < 0) return;
    const ParamInfo& p = d.params[i];
    expect(v >= p.min && v <= p.max, at + ": " + id + " is out of range");
    expect(p.taper != Taper::Stepped || v == std::round(v), at + ": " + id + " is between two steps");
    expect(!sonora::presets::never_in_a_preset(id), at + ": " + id + " is not a preset's to set");
}

// Set and prepared as a host would: the processor takes the values and runs.
void check_on_processor(const Make& make, const std::string& at, const std::map<std::string, float>& params) {
    auto p = make();
    for (const auto& [id, v] : params) {
        const int i = index_of(p->descriptor(), id);
        if (i < 0) continue;  // said above
        const auto index = static_cast<std::uint32_t>(i);
        expect(p->set_param(index, v), at + ": " + id + " was refused");
        expect(std::fabs(p->param(index) - v) <= 1e-4f * std::max(1.0f, std::fabs(v)), at + ": " + id + " did not hold");
    }
    bool prepared = false;
    for (const std::uint32_t channels : {1u, 2u}) prepared = p->prepare(48000.0, 512, channels) || prepared;
    expect(prepared, at + ": the processor does not prepare");
}

void check_file(const std::string& native, const std::string& bytes) {
    sonora::presets::ParamPresetFile file;
    std::string error;
    if (!sonora::presets::parse_param_presets(bytes, file, error)) return expect(false, native + ": " + error);
    expect(file.plugin == native, native + ": the file is for " + file.plugin);
    expect(!file.presets.empty(), native + ": the file holds no preset");
    const auto make = kProcessors.find(native);
    if (make == kProcessors.end()) return expect(false, native + ": add its factory to this test's table");
    const auto processor = make->second();
    const Descriptor& d = processor->descriptor();
    for (const std::string& id : file.keep) expect(index_of(d, id) >= 0, native + ": keep names " + id + ", which it lacks");
    std::set<std::map<std::string, float>> seen;
    for (const auto& preset : file.presets) {
        const std::string at = native + " / " + preset.name;
        expect(!names_a_brand(preset.name) && !names_a_brand(preset.group), at + ": names a brand");
        expect(!preset.params.empty(), at + ": sets nothing");
        expect(seen.insert(preset.params).second, at + ": the same values as another preset");
        for (const auto& [id, v] : preset.params) {
            check_value(d, at, id, v);
            expect(file.keep.count(id) == 0, at + ": sets " + id + ", which the file keeps out of presets");
        }
        check_on_processor(make->second, at, preset.params);
    }
}

}  // namespace

int main() {
    int files = 0;
    for (const auto& dir : std::filesystem::directory_iterator(SONORA_NATIVE_DIR)) {
        std::ifstream in(dir.path() / "presets.json", std::ios::binary);
        if (!in) continue;
        std::stringstream bytes;
        bytes << in.rdbuf();
        check_file(dir.path().filename().string(), bytes.str());
        ++files;
    }
    expect(files >= 23, "found " + std::to_string(files) + " preset files, want the 23 shipped (ADR-0393)");
    if (failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failed);
        return 1;
    }
    std::printf("native factory presets: %d files, all passed\n", files);
    return 0;
}

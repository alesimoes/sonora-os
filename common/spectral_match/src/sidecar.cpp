// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/spectral_match/sidecar.h"

#include "sonora/spectral_match/match_loop.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace sonora::spectral_match {
namespace {

constexpr char kMagic[4] = {'S', 'M', 'G', 'C'};
constexpr std::uint32_t kVersion = 1;
constexpr const char* kSidecarSchema = "sonora.spectral_match/1";

void put32(std::string& o, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) o.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
}
std::uint32_t get32(const std::string& s, std::size_t at) {
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= std::uint32_t(static_cast<unsigned char>(s[at + std::size_t(i)])) << (8 * i);
    return v;
}

std::string num(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.17g", v);
    return b;
}

std::string quoted(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += c;
        else if (static_cast<unsigned char>(c) < 0x20) o += ' ';
        else o += c;
    }
    return o + "\"";
}

// A flat object of strings, numbers and booleans: what the sidecar is.
struct Flat {
    std::map<std::string, std::string> strings, numbers;
    std::map<std::string, bool> bools;
};

bool parse_flat(const std::string& j, Flat& f, std::string& why) {
    std::size_t i = 0;
    auto ws = [&] { while (i < j.size() && (j[i] == ' ' || j[i] == '\n' || j[i] == '\t' || j[i] == '\r')) ++i; };
    auto str = [&](std::string& out) {
        if (i >= j.size() || j[i] != '"') return false;
        ++i;
        out.clear();
        while (i < j.size() && j[i] != '"') {
            if (j[i] == '\\') ++i;
            if (i >= j.size()) return false;
            out.push_back(j[i++]);
        }
        if (i >= j.size()) return false;
        ++i;
        return true;
    };
    ws();
    if (i >= j.size() || j[i++] != '{') return why = "not a JSON object", false;
    for (bool first = true;; first = false) {
        ws();
        if (i < j.size() && j[i] == '}') return ++i, true;
        if (!first) {
            if (i >= j.size() || j[i++] != ',') return why = "expected a comma", false;
            ws();
        }
        std::string key;
        if (!str(key)) return why = "expected a key", false;
        ws();
        if (i >= j.size() || j[i++] != ':') return why = "expected a colon after \"" + key + "\"", false;
        ws();
        if (f.strings.count(key) || f.numbers.count(key) || f.bools.count(key)) return why = "repeated key \"" + key + "\"", false;
        if (i < j.size() && j[i] == '"') {
            if (!str(f.strings[key])) return why = "bad string for \"" + key + "\"", false;
        } else if (j.compare(i, 4, "true") == 0) {
            f.bools[key] = true, i += 4;
        } else if (j.compare(i, 5, "false") == 0) {
            f.bools[key] = false, i += 5;
        } else {
            const char* b = j.c_str() + i;
            char* e = nullptr;
            const double v = std::strtod(b, &e);
            if (e == b || !std::isfinite(v)) return why = "bad number for \"" + key + "\"", false;
            f.numbers[key] = std::string(b, static_cast<const char*>(e));
            i += static_cast<std::size_t>(e - b);
        }
    }
}

}  // namespace

std::string encode_gain_file(const GainCurve& g) {
    std::string o(kMagic, 4);
    put32(o, kVersion);
    put32(o, static_cast<std::uint32_t>(std::lround(g.sample_rate)));
    put32(o, kFftSize);
    put32(o, static_cast<std::uint32_t>(g.gain_db.size()));
    for (float v : g.gain_db) {
        std::uint32_t bits;
        std::memcpy(&bits, &v, 4);
        put32(o, bits);
    }
    return o;
}

bool decode_gain_file(const std::string& b, GainCurve& out, std::string& why) {
    if (b.size() < 20 || std::memcmp(b.data(), kMagic, 4) != 0) return why = "not a spectral match gain file", false;
    if (get32(b, 4) != kVersion) return why = "unknown gain file version", false;
    const std::uint32_t rate = get32(b, 8), fft = get32(b, 12), bins = get32(b, 16);
    if (fft != kFftSize || bins != kBins) return why = "the gain file is not " + std::to_string(kFftSize) + " points", false;
    if (rate < 8000 || rate > 768000) return why = "the gain file's sample rate is out of range", false;
    if (b.size() != 20 + std::size_t(bins) * 4) return why = "the gain file is truncated or has trailing bytes", false;
    GainCurve g;
    g.sample_rate = rate;
    g.gain_db.resize(bins);
    for (std::size_t k = 0; k < bins; ++k) {
        const std::uint32_t bits = get32(b, 20 + k * 4);
        std::memcpy(&g.gain_db[k], &bits, 4);
    }
    if (!g.valid()) return why = "a gain is not finite or is outside -24..+12 dB", false;
    out = std::move(g);
    return true;
}

std::string encode_sidecar(const Sidecar& s) {
    std::string o = std::string("{\"schema\":\"") + kSidecarSchema + "\"";
    o += ",\"source_wav\":" + quoted(s.source_wav) + ",\"matched_wav\":" + quoted(s.matched_wav) + ",\"gain_file\":" + quoted(s.gain_file) +
         ",\"reference\":" + quoted(s.reference_name) + ",\"phase\":" + quoted(phase_name(s.phase)) + ",\"tolerance_db\":" + num(s.tolerance_db) +
         ",\"residual_db\":" + num(s.residual_db) + ",\"passes\":" + std::to_string(s.passes) +
         ",\"within_tolerance\":" + (s.within_tolerance ? "true" : "false") + ",\"clamped_bins\":" + std::to_string(s.clamped_bins) +
         ",\"sample_rate\":" + num(s.sample_rate) + ",\"fft_size\":" + std::to_string(s.fft_size) + "}";
    return o;
}

bool decode_sidecar(const std::string& json, Sidecar& out, std::string& why) {
    Flat f;
    if (!parse_flat(json, f, why)) return false;
    auto str = [&](const char* k, std::string& v) {
        auto it = f.strings.find(k);
        if (it == f.strings.end()) return why = std::string("missing \"") + k + "\"", false;
        v = it->second;
        return true;
    };
    auto number = [&](const char* k, double& v) {
        auto it = f.numbers.find(k);
        if (it == f.numbers.end()) return why = std::string("missing number \"") + k + "\"", false;
        v = std::strtod(it->second.c_str(), nullptr);
        return true;
    };
    Sidecar s;
    std::string schema, phase;
    double passes = 0, clamped = 0, fft = 0;
    if (!str("schema", schema)) return false;
    if (schema != kSidecarSchema) return why = "unknown schema " + schema, false;
    if (!str("source_wav", s.source_wav) || !str("matched_wav", s.matched_wav) || !str("gain_file", s.gain_file) ||
        !str("reference", s.reference_name) || !str("phase", phase) || !number("tolerance_db", s.tolerance_db) ||
        !number("residual_db", s.residual_db) || !number("passes", passes) || !number("clamped_bins", clamped) ||
        !number("sample_rate", s.sample_rate) || !number("fft_size", fft))
        return false;
    auto wb = f.bools.find("within_tolerance");
    if (wb == f.bools.end()) return why = "missing \"within_tolerance\"", false;
    s.within_tolerance = wb->second;
    if (f.strings.size() + f.numbers.size() + f.bools.size() != 13) return why = "unknown key", false;
    if (!parse_phase(phase, s.phase)) return why = "unknown phase " + phase, false;
    if (passes < 0 || passes > kMaxPasses || passes != std::floor(passes)) return why = "passes out of range", false;
    if (clamped < 0 || clamped > double(kBins) || clamped != std::floor(clamped)) return why = "clamped_bins out of range", false;
    if (fft != double(kFftSize)) return why = "fft_size is not " + std::to_string(kFftSize), false;
    if (!(s.tolerance_db > 0.0 && s.tolerance_db <= 12.0) || !(s.residual_db >= 0.0) || !(s.sample_rate >= 8000.0)) return why = "a number is out of range", false;
    s.passes = static_cast<int>(passes);
    s.clamped_bins = static_cast<std::size_t>(clamped);
    s.fft_size = kFftSize;
    out = s;
    return true;
}

}  // namespace sonora::spectral_match

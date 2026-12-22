// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/profile_schema2.h"

#include <cmath>

#include "sonora/finisher/classic/json_reader.h"

namespace sonora::finisher::modern {

namespace {

using detail::Reader;

bool parse_kind(Reader& r, const std::string& s, BandKind& out) {
    if (s == "bell") out = BandKind::Bell;
    else if (s == "notch") out = BandKind::Notch;
    else if (s == "low_shelf") out = BandKind::LowShelf;
    else if (s == "high_shelf") out = BandKind::HighShelf;
    else return r.fail("taste kind \"" + s + "\" is not bell, notch, low_shelf or high_shelf");
    return true;
}

bool parse_origin(Reader& r, const std::string& s, TasteOrigin& out) {
    if (s == "generic") out = TasteOrigin::Generic;
    else if (s == "recording") out = TasteOrigin::Recording;
    else return r.fail("taste origin \"" + s + "\" is not generic or recording");
    return true;
}

bool parse_taste(Reader& r, const json::Value& v, TasteEntry& e) {
    if (!v.is_object()) return r.fail("a taste entry is not an object");
    if (!r.only(v, {"kind", "hz", "gain_db", "q", "origin", "lane"}, "a taste entry")) return false;
    std::string kind, origin;
    if (!r.text(v, "kind", kind) || !parse_kind(r, kind, e.kind)) return false;
    if (!r.number(v, "hz", e.hz) || !r.number(v, "gain_db", e.gain_db) || !r.number(v, "q", e.q)) return false;
    if (!r.text(v, "origin", origin) || !parse_origin(r, origin, e.origin)) return false;
    if (v.find("lane") != nullptr && !r.text(v, "lane", e.lane)) return false;
    return true;
}

bool parse_cut(Reader& r, const json::Value& v, CutBand& c) {
    if (!v.is_object()) return r.fail("a cut band is not an object");
    return r.only(v, {"lo_hz", "hi_hz"}, "a cut band") && r.number(v, "lo_hz", c.lo_hz) &&
           r.number(v, "hi_hz", c.hi_hz);
}

bool finite_positive(double x) { return std::isfinite(x) && x > 0.0; }

bool in_cut(const ModernTonal& t, double hz) {
    for (const CutBand& c : t.cut)
        if (hz >= c.lo_hz && hz <= c.hi_hz) return true;
    return false;
}

// One boost against the cut and sub rules; `sub_sum` gathers the boosts
// under 60 Hz for the cap.
bool check_gain(const ModernTonal& t, double hz, double gain_db, const char* what, double& sub_sum,
                std::string& error) {
    if (!finite_positive(hz) || !std::isfinite(gain_db)) {
        error = std::string(what) + ": frequency or gain is not finite";
        return false;
    }
    if (gain_db <= 0.0) return true;
    if (in_cut(t, hz)) {
        error = std::string(what) + ": gain in a cut band at " + std::to_string(hz) + " Hz";
        return false;
    }
    if (hz < kSubHz) {
        if (!(t.hpf_hz > 0.0 && t.hpf_hz <= hz * 0.5)) {
            error = std::string(what) + ": boost under 60 Hz needs an HPF at or below half its frequency";
            return false;
        }
        sub_sum += gain_db;
    }
    return true;
}

}  // namespace

bool parse_modern_block(const json::Value& block, ModernTonal& out, std::string& error) {
    Reader r("modern");
    out = ModernTonal{};
    bool ok = block.is_object() || r.fail("the block is not an object");
    ok = ok && r.only(block, {"low_boost_max_db", "hpf_hz", "cut", "taste"}, "the modern block");
    ok = ok && r.number(block, "low_boost_max_db", out.low_boost_max_db) && r.number(block, "hpf_hz", out.hpf_hz);
    const json::Value* cut = ok ? r.array(block, "cut") : nullptr;
    const json::Value* taste = cut != nullptr ? r.array(block, "taste") : nullptr;
    if (taste != nullptr) {
        for (const json::Value& v : cut->items()) {
            out.cut.emplace_back();
            if (!parse_cut(r, v, out.cut.back())) break;
        }
        for (const json::Value& v : taste->items()) {
            if (!r.error.empty()) break;
            out.taste.emplace_back();
            if (!parse_taste(r, v, out.taste.back())) break;
        }
    }
    error = r.error;
    return error.empty();
}

namespace {

// The class D gate both Master curves carry (ADR-0011 3.5).
template <typename Curve>
bool parse_cpu_gate(Reader& r, const json::Value& v, Curve& out, const char* what) {
    if (!v.is_object() || !r.only(v, {"mode", "p999_us", "max_us", "delta_us"}, what)) return false;
    std::string mode;
    if (!r.text(v, "mode", mode) || !r.number(v, "p999_us", out.p999_us) || !r.number(v, "max_us", out.max_us) ||
        !r.number(v, "delta_us", out.delta_us))
        return false;
    if (mode == "gated") out.gated = true;
    else if (mode == "on") out.gated = false;
    else return r.fail("cpu mode \"" + mode + "\" is not on or gated");
    // On only with the measured figure inside class D (ADR-0011 3.5).
    if (!out.gated && !(out.p999_us > 0.0 && out.p999_us <= kClassDP999Us && out.max_us > 0.0 &&
                        out.max_us <= kClassDMaxUs))
        return r.fail("cpu mode on needs p999_us <= 400 and max_us <= 800 (class D, ADR-0011 3.5)");
    return true;
}

bool parse_loud_cpu(Reader& r, const json::Value& v, LoudCurve& out) {
    return parse_cpu_gate(r, v, out, "loud_curve cpu");
}

}  // namespace

bool parse_loud_curve(const json::Value& block, LoudCurve& out, std::string& error) {
    Reader r("loud_curve");
    out = LoudCurve{};
    bool ok = block.is_object() || r.fail("the block is not an object");
    ok = ok && r.only(block, {"input_db", "ceiling_db", "makeup_db", "softness", "smoothing_ms", "cpu"},
                      "the loud_curve block");
    ok = ok && r.number(block, "input_db", out.input_db) && r.number(block, "ceiling_db", out.ceiling_db) &&
         r.number(block, "makeup_db", out.makeup_db) && r.number(block, "softness", out.softness) &&
         r.number(block, "smoothing_ms", out.smoothing_ms);
    const json::Value* cpu = ok ? block.find("cpu") : nullptr;
    ok = ok && (cpu != nullptr || r.fail("\"cpu\" is missing")) && parse_loud_cpu(r, *cpu, out);
    // `loud` reaches 200 %: the numbers at 100 % must keep the clip's ranges there.
    if (ok && !(out.input_db >= 0.0 && out.input_db <= 9.0)) ok = r.fail("input_db: not within 0..+9 dB");
    if (ok && !(out.ceiling_db <= 0.0 && out.ceiling_db >= -6.0)) ok = r.fail("ceiling_db: not within -6..0 dB");
    if (ok && !(out.makeup_db >= 0.0 && out.makeup_db <= 6.0)) ok = r.fail("makeup_db: not within 0..+6 dB");
    if (ok && !(out.softness >= 0.0 && out.softness <= 100.0)) ok = r.fail("softness: not within 0..100 %");
    if (ok && !(out.smoothing_ms >= 1.0 && out.smoothing_ms <= 200.0))
        ok = r.fail("smoothing_ms: not within 1..200 ms");
    error = r.error;
    out.present = ok;
    return ok;
}

bool validate(const ModernTonal& t, std::string& error) {
    if (!std::isfinite(t.low_boost_max_db) || t.low_boost_max_db < 0.0) {
        error = "low_boost_max_db: not a finite value >= 0";
        return false;
    }
    if (!std::isfinite(t.hpf_hz) || t.hpf_hz < 0.0) {
        error = "hpf_hz: not a finite value >= 0";
        return false;
    }
    for (const CutBand& c : t.cut) {
        if (!finite_positive(c.lo_hz) || !(c.hi_hz > c.lo_hz) || !std::isfinite(c.hi_hz)) {
            error = "cut: a band needs 0 < lo_hz < hi_hz";
            return false;
        }
    }
    if (t.taste.size() > kMaxTaste) {
        error = "taste: more than 12 entries";
        return false;
    }
    double sub_sum = 0.0;
    for (const TargetPoint& p : t.target)
        if (!check_gain(t, p.hz, p.gain_db, "target", sub_sum, error)) return false;
    for (const TasteEntry& e : t.taste) {
        if (!finite_positive(e.q)) {
            error = "taste: q is not a finite value > 0";
            return false;
        }
        if (!check_gain(t, e.hz, e.gain_db, "taste", sub_sum, error)) return false;
    }
    if (sub_sum > t.low_boost_max_db) {
        error = "low_boost_max_db: the boosts under 60 Hz sum to " + std::to_string(sub_sum) + " dB";
        return false;
    }
    return true;
}

bool parse_tone_curve(const json::Value& block, ToneCurve& out, std::string& error) {
    Reader r("tone_curve");
    out = ToneCurve{};
    bool ok = block.is_object() || r.fail("the block is not an object");
    ok = ok && r.only(block, {"shelf_hz", "shelf_q", "shelf_db_per_pct", "bell_hz", "bell_q", "bell_db_per_pct",
                              "smoothing_ms", "cpu"},
                      "the tone_curve block");
    ok = ok && r.number(block, "shelf_hz", out.shelf_hz) && r.number(block, "shelf_q", out.shelf_q) &&
         r.number(block, "shelf_db_per_pct", out.shelf_db_per_pct) && r.number(block, "bell_hz", out.bell_hz) &&
         r.number(block, "bell_q", out.bell_q) && r.number(block, "bell_db_per_pct", out.bell_db_per_pct) &&
         r.number(block, "smoothing_ms", out.smoothing_ms);
    const json::Value* cpu = ok ? block.find("cpu") : nullptr;
    ok = ok && (cpu != nullptr || r.fail("\"cpu\" is missing")) && parse_cpu_gate(r, *cpu, out, "tone_curve cpu");
    // Broad moves only: +-100 % may not ask more than the 6 dB the plan allows
    // per section, and the corners stay where a matched design holds at 44.1 kHz.
    if (ok && !(out.shelf_hz >= 1000.0 && out.shelf_hz <= 12000.0)) ok = r.fail("shelf_hz: not within 1..12 kHz");
    if (ok && !(out.bell_hz >= 40.0 && out.bell_hz <= 400.0)) ok = r.fail("bell_hz: not within 40..400 Hz");
    if (ok && !(out.shelf_q >= 0.3 && out.shelf_q <= 2.0)) ok = r.fail("shelf_q: not within 0.3..2");
    if (ok && !(out.bell_q >= 0.3 && out.bell_q <= 4.0)) ok = r.fail("bell_q: not within 0.3..4");
    if (ok && !(std::fabs(out.shelf_db_per_pct) <= 0.06)) ok = r.fail("shelf_db_per_pct: more than 6 dB at 100 %");
    if (ok && !(std::fabs(out.bell_db_per_pct) <= 0.06)) ok = r.fail("bell_db_per_pct: more than 6 dB at 100 %");
    if (ok && !(out.smoothing_ms >= 1.0 && out.smoothing_ms <= 200.0))
        ok = r.fail("smoothing_ms: not within 1..200 ms");
    error = r.error;
    out.present = ok;
    return ok;
}

}  // namespace sonora::finisher::modern

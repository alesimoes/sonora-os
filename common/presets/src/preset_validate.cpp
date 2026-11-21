// SPDX-License-Identifier: GPL-3.0-or-later
//
// Policy checks (ADR-0330 §3). Ranges are the ones the five searches can
// produce (ADR-0309/0312/0313/0315/0318) with headroom; anything outside is
// a damaged or hostile file, not a style.
#include <algorithm>
#include <cmath>
#include <set>

#include "sonora/json/json.h"
#include "sonora/presets/preset_validate.h"

namespace sonora::presets {
namespace {

// Closed vocabulary: descriptors of sound, never of who made it. A new word
// is an ADR-0330 amendment, so the agent cannot smuggle a name in as a tag.
const char* const kTags[] = {
    "aggressive", "airy",   "bright", "clean",  "compressed", "dark",    "dense",
    "dry",        "fizzy",  "glassy", "loose",  "modern",     "natural", "open",
    "punchy",     "round",  "scooped", "smooth", "thick",     "thin",    "tight",
    "upfront",    "vintage", "warm",  "wet",    "wide",
};

class Check {
public:
    explicit Check(Errors& e) : errors_(e) {}
    void fail(const std::string& f, const std::string& why) { errors_.push_back({f, why}); }

    void range(const std::string& f, float v, float lo, float hi) {
        if (!(v >= lo && v <= hi))
            fail(f, "out of range [" + std::to_string(lo) + ", " + std::to_string(hi) + "]");
    }
    void opt_range(const std::string& f, const std::optional<float>& v, float lo, float hi) {
        if (v) range(f, *v, lo, hi);
    }

    // Free text: UTF-8, a byte cap, no control characters but newline/tab
    // where `multiline`, and nothing that reads as a local path (§3: a
    // preset never carries one; the owner's folders must not leak).
    void text(const std::string& f, const std::string& s, std::size_t cap, bool multiline) {
        if (s.size() > cap) fail(f, "longer than " + std::to_string(cap) + " bytes");
        if (!json::valid_utf8(s)) return fail(f, "not valid UTF-8");
        for (unsigned char c : s) {
            if (c < 0x20 && !(multiline && (c == '\n' || c == '\t'))) return fail(f, "control character");
            if (c == 0x7f) return fail(f, "control character");
        }
        static const char* const kPathish[] = {"~/", "\\", "/home/", "/mnt/", "/media/",
                                               "/Users/", "/tmp/", "file:", "../", ":/"};
        for (const char* p : kPathish) {
            const std::string needle = p;
            // "://" is a URL scheme, allowed in attribution and notes.
            std::size_t at = s.find(needle);
            while (at != std::string::npos) {
                const bool url = needle == ":/" && s.compare(at, 3, "://") == 0;
                if (!url) return fail(f, "looks like a file path");
                at = s.find(needle, at + 1);
            }
        }
    }

    // Identifiers: lower-case ASCII, digits, '.', '_', '-'; no separators.
    void ident(const std::string& f, const std::string& s, std::size_t cap) {
        if (s.empty() || s.size() > cap) return fail(f, "empty or too long");
        for (char c : s) {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' ||
                            c == '_' || c == '-';
            if (!ok) return fail(f, "not an identifier [a-z0-9._-]");
        }
        if (s.front() == '.' || s.find("..") != std::string::npos) fail(f, "not an identifier");
    }

    void hex64(const std::string& f, const std::string& s) {
        const bool ok = s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) {
                            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                        });
        if (!ok) fail(f, "not 64 lower-case hex digits");
    }

private:
    Errors& errors_;
};

void check_name(Check& c, const std::string& name) {
    if (name.empty() || name.find_first_not_of(' ') == std::string::npos)
        return c.fail("name", "empty");
    c.text("name", name, kMaxName, false);
    if (name.find('/') != std::string::npos || name.front() == '.' || name.front() == ' ' ||
        name.back() == ' ')
        c.fail("name", "no '/', no leading '.', no surrounding spaces");
}

void check_style(Check& c, const Preset& p) {
    const Style& s = p.style;
    if (s.tags.size() > kMaxTags) c.fail("style.tags", "more than 16 tags");
    std::set<std::string> seen;
    for (const auto& t : s.tags) {
        if (!std::any_of(std::begin(kTags), std::end(kTags), [&](const char* k) { return t == k; }))
            c.fail("style.tags", "unknown tag '" + t.substr(0, 32) + "'");
        if (!seen.insert(t).second) c.fail("style.tags", "duplicate tag");
    }
    c.opt_range("style.tilt_db_oct", s.tilt_db_oct, -12.0f, 12.0f);
    c.opt_range("style.low_db", s.low_db, -60.0f, 60.0f);
    c.opt_range("style.mid_db", s.mid_db, -60.0f, 60.0f);
    c.opt_range("style.high_db", s.high_db, -60.0f, 60.0f);
    c.opt_range("style.crest_db", s.crest_db, 0.0f, 40.0f);
    c.opt_range("style.lufs", s.lufs, -70.0f, 0.0f);
    if (s.gain_class && p.family != Family::Guitar)
        c.fail("style.gain_class", "only for the guitar family");
}

void check_chain(Check& c, const Preset& p, const PluginCatalog& catalog) {
    if (p.chain.empty() && !p.neural) c.fail("chain", "empty, and no neural asset");
    if (p.chain.size() > kMaxChain) c.fail("chain", "more than 32 plugins");
    std::set<int> slots;
    for (std::size_t i = 0; i < p.chain.size(); ++i) {
        const ChainSlot& s = p.chain[i];
        const std::string f = "chain[" + std::to_string(i) + "]";
        if (!slots.insert(s.slot).second) c.fail(f + ".slot", "duplicate slot");
        if (s.slot < 0 || s.slot >= static_cast<int>(kMaxChain)) c.fail(f + ".slot", "out of range");
        if (!catalog.has_plugin(s.plugin_id)) {
            c.fail(f + ".plugin_id", "unknown plugin (native plugins only)");
            continue;
        }
        for (const auto& kv : s.params) {
            ParamRange r;
            const std::string pf = f + ".params." + kv.first;
            if (!catalog.param_range(s.plugin_id, kv.first, r)) c.fail(pf, "unknown parameter");
            else c.range(pf, kv.second, r.min, r.max);
        }
    }
}

void check_neural(Check& c, const Preset& p) {
    if (!p.neural) return;
    c.hex64("neural.sha256", p.neural->sha256);
    if (p.neural->eco_sha256) {
        c.hex64("neural.eco_sha256", *p.neural->eco_sha256);
        if (*p.neural->eco_sha256 == p.neural->sha256)
            c.fail("neural.eco_sha256", "same as the full model");
    }
    if (p.family != Family::Guitar) c.fail("neural", "neural assets are for the guitar family");
}

void check_targets(Check& c, const Targets& t) {
    if (t.curve.size() > kMaxCurvePoints) c.fail("targets.curve", "more than 512 points");
    for (std::size_t i = 0; i < t.curve.size(); ++i) {
        const std::string f = "targets.curve[" + std::to_string(i) + "]";
        c.range(f + ".hz", t.curve[i].hz, 10.0f, 24000.0f);
        c.range(f + ".db", t.curve[i].db, -60.0f, 60.0f);
        if (i > 0 && !(t.curve[i].hz > t.curve[i - 1].hz)) c.fail(f, "hz not strictly ascending");
    }
    c.range("targets.curve_tolerance_db", t.curve_tolerance_db, 0.0f, 24.0f);
    if (t.metrics.size() > kMaxMetrics) c.fail("targets.metrics", "more than 64 metrics");
    for (const auto& kv : t.metrics) {
        const std::string f = "targets.metrics." + kv.first;
        c.ident(f, kv.first, 32);
        c.range(f + ".value", kv.second.value, -1.0e6f, 1.0e6f);
        c.range(f + ".tolerance", kv.second.tolerance, 0.0f, 1.0e6f);
    }
}

bool utc_stamp(const std::string& s) {
    // YYYY-MM-DDTHH:MM:SSZ, digits where digits go.
    static const char kShape[] = "dddd-dd-ddTdd:dd:ddZ";
    if (s.size() != sizeof(kShape) - 1) return false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const bool digit = s[i] >= '0' && s[i] <= '9';
        if (kShape[i] == 'd' ? !digit : s[i] != kShape[i]) return false;
    }
    const int month = (s[5] - '0') * 10 + (s[6] - '0');
    const int day = (s[8] - '0') * 10 + (s[9] - '0');
    const int hour = (s[11] - '0') * 10 + (s[12] - '0');
    return month >= 1 && month <= 12 && day >= 1 && day <= 31 && hour <= 23 &&
           s[14] <= '5' && s[17] <= '5';
}

void check_provenance(Check& c, const Provenance& p) {
    if (!utc_stamp(p.created)) c.fail("provenance.created", "not YYYY-MM-DDTHH:MM:SSZ");
    c.ident("provenance.generator.tool", p.generator.tool, 64);
    c.text("provenance.generator.version", p.generator.version, 32, false);
    if (p.generator.version.empty()) c.fail("provenance.generator.version", "empty");
    if (p.generator.seed < 0) c.fail("provenance.generator.seed", "negative");
    c.text("provenance.generator.recipe", p.generator.recipe, kMaxRecipe, true);
}

void check_licence(Check& c, const Preset& p) {
    const Licence& l = p.licence;
    const bool spdx_ok = !l.spdx.empty() && l.spdx.size() <= 64 &&
                         std::all_of(l.spdx.begin(), l.spdx.end(), [](char ch) {
                             return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                                    (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' ||
                                    ch == '+';
                         });
    if (!spdx_ok) c.fail("licence.spdx", "not an SPDX identifier");
    c.text("licence.attribution", l.attribution, kMaxAttribution, false);
    // An NC licence without the flag would let the weights or data ship
    // (ADR-0321 check_shippable); the flag is what every gate reads.
    if (l.spdx.find("-NC") != std::string::npos && !l.non_commercial)
        c.fail("licence.non_commercial", "licence is non-commercial but not labelled so");
    if (l.non_commercial && p.provenance.source == Source::Factory)
        c.fail("licence.non_commercial", "a factory preset never carries an NC licence");
    if (l.spdx.compare(0, 5, "CC-BY") == 0 && l.attribution.empty())
        c.fail("licence.attribution", "required by " + l.spdx);
}

}  // namespace

bool validate(const Preset& p, const PluginCatalog& catalog, Errors& errors) {
    const std::size_t before = errors.size();
    Check c(errors);
    check_name(c, p.name);
    c.text("notes", p.notes, kMaxNotes, true);
    check_style(c, p);
    check_chain(c, p, catalog);
    check_neural(c, p);
    check_targets(c, p.targets);
    check_provenance(c, p.provenance);
    check_licence(c, p);
    return errors.size() == before;
}

bool load_preset(std::string_view bytes, const PluginCatalog& catalog, Preset& out,
                 Errors& errors) {
    Preset p;
    if (!parse_preset(bytes, p, errors)) return false;
    if (!validate(p, catalog, errors)) return false;
    out = std::move(p);
    return true;
}

}  // namespace sonora::presets

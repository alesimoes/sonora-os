// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0330 contract, structure: round trip, canonical bytes, and every
// structural refusal (missing, unknown, version, hash, truncation, caps).
#include <algorithm>
#include <cmath>
#include <limits>

#include "presets_fixture.h"
#include "sonora/json/json.h"

using namespace sonora::presets;
using presets_test::bytes_of;
using presets_test::has_error;
using presets_test::sample;

namespace {

// Edits the document's DOM, then writes it back canonically, keeping the
// stored hash: what a hand edit or a hostile tool would leave.
template <typename F>
std::string edited(const std::string& bytes, F edit) {
    sonora::json::Value doc;
    sonora::json::Error err;
    CHECK(sonora::json::parse(bytes, doc, err));
    edit(doc);
    std::string out, why;
    CHECK(sonora::json::write(doc, out, why));
    return out;
}

void erase(sonora::json::Value& obj, const std::string& key) {
    auto& m = obj.members();
    m.erase(std::remove_if(m.begin(), m.end(), [&](const auto& kv) { return kv.first == key; }),
            m.end());
}

void round_trip() {
    const Preset p = sample();
    const std::string a = bytes_of(p);
    Preset q;
    Errors e;
    CHECK(parse_preset(a, q, e));
    CHECK(e.empty());
    CHECK(q.name == p.name && q.notes == p.notes && q.family == Family::Guitar);
    CHECK(q.chain.size() == 2 && q.chain[0].slot == 0 && q.chain[0].params.at("gain") == 6.5f);
    CHECK(q.neural && q.neural->eco_sha256 && *q.neural->eco_sha256 == std::string(64, 'b'));
    CHECK(q.targets.metrics.at("presence_db").tolerance == 0.5f);
    CHECK(q.provenance.generator.seed == 42 && q.licence.spdx == "CC-BY-4.0");
    CHECK(q.style.gain_class && *q.style.gain_class == GainClass::Edge);
    CHECK(!q.style.mid_db);  // absent optional stays absent
    CHECK(bytes_of(q) == a);  // byte-identical second generation
    CHECK(a.find("\"sha256\": \"" + content_sha256(p) + "\"") != std::string::npos);
}

void deterministic_order() {
    Preset p = sample();
    Preset q = sample();
    std::reverse(q.chain.begin(), q.chain.end());
    std::reverse(q.style.tags.begin(), q.style.tags.end());
    CHECK(bytes_of(p) == bytes_of(q));
    const std::string b = bytes_of(p);
    CHECK(b.find("\"tight\", \"warm\"") != std::string::npos);
    CHECK(b.find("\"gain\"") < b.find("\"tone\""));
    CHECK(b.find("sonora.test_drive") < b.find("sonora.test_eq"));  // slot 0 first
    CHECK(b.find("\"format\"") < b.find("\"sha256\""));
    p.neural.reset();
    CHECK(bytes_of(p).find("\"neural\"") == std::string::npos);
}

void missing_fields() {
    const std::string b = bytes_of(sample());
    for (const char* key : {"name", "family", "chain", "targets", "provenance", "licence",
                            "sha256", "style", "notes"}) {
        Preset out;
        out.name = "untouched";
        Errors e;
        CHECK(!parse_preset(edited(b, [&](auto& d) { erase(d, key); }), out, e));
        CHECK(has_error(e, key));
        CHECK(out.name == "untouched");  // never loaded in part
    }
    Errors e;
    Preset out;
    CHECK(!parse_preset(edited(b, [](auto& d) { erase(*d.find("licence"), "non_commercial"); }),
                        out, e));
    CHECK(has_error(e, "licence.non_commercial"));
}

void unknown_and_wrong_types() {
    const std::string b = bytes_of(sample());
    Preset out;
    Errors e;
    CHECK(!parse_preset(edited(b, [](auto& d) { d.set("path", sonora::json::Value::string("x")); }),
                        out, e));
    CHECK(has_error(e, "path"));
    e.clear();
    CHECK(!parse_preset(edited(b, [](auto& d) {
                            d.find("provenance")->set("esr_heldout",
                                                      sonora::json::Value::integer(1));
                        }),
                        out, e));
    CHECK(has_error(e, "provenance.esr_heldout"));
    e.clear();
    CHECK(!parse_preset(edited(b, [](auto& d) { *d.find("family") = sonora::json::Value::string("kazoo"); }),
                        out, e));
    CHECK(has_error(e, "family"));
    e.clear();
    CHECK(!parse_preset(edited(b, [](auto& d) {
                            *d.find("chain")->items()[0].find("slot") =
                                sonora::json::Value::string("0");
                        }),
                        out, e));
    CHECK(has_error(e, "chain[0].slot"));
}

void version() {
    const std::string b = bytes_of(sample());
    Preset out;
    Errors e;
    CHECK(!parse_preset(edited(b, [](auto& d) {
                            *d.find("format") = sonora::json::Value::string("sonora.preset/2");
                            d.set("future_field", sonora::json::Value::integer(1));
                        }),
                        out, e));
    CHECK(e.size() == 1 && e[0].field == "format");
    CHECK(e[0].reason.find("newer") != std::string::npos);
    e.clear();
    CHECK(!parse_preset(edited(b, [](auto& d) { *d.find("format") = sonora::json::Value::string("x"); }),
                        out, e));
    CHECK(has_error(e, "format"));
}

void hash_tampered() {
    const std::string b = bytes_of(sample());
    std::string t = b;
    const std::size_t at = t.find("6.5");
    CHECK(at != std::string::npos);
    t.replace(at, 3, "7.5");
    Preset out;
    Errors e;
    CHECK(!parse_preset(t, out, e));
    CHECK(has_error(e, "sha256"));
    e.clear();
    CHECK(!parse_preset(edited(b, [](auto& d) {
                            *d.find("sha256") = sonora::json::Value::string(std::string(64, '0'));
                        }),
                        out, e));
    CHECK(has_error(e, "sha256"));
    // Spacing is not content: a re-indented file still verifies.
    std::string spaced = b;
    spaced.insert(1, "\n\n   ");
    e.clear();
    CHECK(parse_preset(spaced, out, e));
}

void truncated_and_caps() {
    const std::string b = bytes_of(sample());
    Preset out;
    Errors e;
    for (std::size_t cut : {std::size_t{0}, std::size_t{1}, b.size() / 2, b.size() - 2}) {
        e.clear();
        CHECK(!parse_preset(b.substr(0, cut), out, e));
        CHECK(!e.empty());
    }
    e.clear();
    CHECK(!parse_preset(std::string(kMaxFileBytes + 1, ' '), out, e));
    CHECK(e[0].reason.find("256 KB") != std::string::npos);
    e.clear();
    std::string bad = b;
    bad.replace(bad.find("Synthetic"), 1, "\xC3\x28");  // invalid UTF-8
    CHECK(!parse_preset(bad, out, e));
}

void non_finite_not_written() {
    Preset p = sample();
    p.chain[0].params["low_gain_db"] = std::numeric_limits<float>::quiet_NaN();
    std::string out;
    Errors e;
    CHECK(!write_preset(p, out, e));
    CHECK(has_error(e, "chain[1].params.low_gain_db"));
    CHECK(content_sha256(p).empty());
}

}  // namespace

int main() {
    round_trip();
    deterministic_order();
    missing_fields();
    unknown_and_wrong_types();
    version();
    hash_tampered();
    truncated_and_caps();
    non_finite_not_written();
    std::printf("presets_contract: ok\n");
    return 0;
}

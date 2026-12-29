// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_faceplates: Which catalog entry gets which faceplate, and the rack tables against the processors.
#include "faceplates_common.h"

namespace faceplates {

int choosing() {
    const Faceplate* f = faceplate_for(facecat::opto());
    CHECK(f != nullptr && std::string(f->kind) == "lume" && std::string(f->product) == "AS-2A");
    CHECK(std::string(faceplate_for(facecat::fet())->kind) == "talon");
    CHECK(std::string(faceplate_for(facecat::passiveeq())->kind) == "aurea");
    CHECK(std::string(faceplate_for(facecat::tape())->kind) == "tape");
    CHECK(std::string(faceplate_for(facecat::echo())->kind) == "echo");
    CHECK(std::string(faceplate_for(facecat::dehum())->kind) == "dehum");
    // A format whose id is not the URI: the vendor and the name decide.
    api::PluginInfo vst = facecat::fet();
    vst.id = "ABCDEF0123456789";
    CHECK(faceplate_for(vst) != nullptr);
    vst.vendor = "Someone else";
    CHECK(faceplate_for(vst) == nullptr);
    // The mono bundle a mono track gets ("<name>-mono", "... (mono)") has the same faceplate.
    api::PluginInfo mono = facecat::opto();
    mono.id = "urn:sonora:native:opto-mono";
    mono.name = "AS-2A (mono)";
    CHECK(faceplate_for(mono) != nullptr && faceplate_for(mono)->kind == "lume");
    mono.id = "0123456789ABCDEF";
    CHECK(faceplate_for(mono) != nullptr);
    // A parameter the panel carries is missing: no faceplate, the generic panel.
    api::PluginInfo cut = facecat::opto();
    cut.params.erase(cut.params.begin() + 1);   // peak_reduction (the first is the bundle's enable switch)
    CHECK(faceplate_for(cut) == nullptr);
    CHECK(faceplate_for(plain()) == nullptr);
    // A panel prints the plugin's own "AS <Name>" or "AS-<number>" (owner, 2026-12-07).
    for (const Faceplate& each : sonora::ui::faceplates())
        CHECK(each.product.rfind("AS", 0) == 0 && each.product == each.name);
    return 0;
}

// The rack faceplates: every one is chosen for its processor, refused when a
// control's parameter is missing, and every key a faceplate (drawn or rack)
// puts under the hand is a parameter id in that processor's own source: a
// table that drifted from the processor would fall back to the generic panel
// for ever, silently.
// A band's controls are one colour and one column, and no two controls of the
// mastering console carry the same name (it had two knobs called FREQ).
int bands_named() {
    const FaceRack* eq = nullptr;
    const FaceRack* master = nullptr;
    for (const FaceRack& r : face_racks()) {
        if (std::string(r.native) == "eq") eq = &r;
        if (std::string(r.native) == "mastering") master = &r;
    }
    CHECK(eq != nullptr && master != nullptr);
    const auto find = [](const FaceRack& r, const std::string& key) -> const FaceControl* {
        for (const FaceControl& c : r.controls)
            if (key == c.key) return &c;
        return nullptr;
    };
    // The equalizer: the node numbers of its response graph, band by band.
    const std::pair<const char*, int> eq_bands[] = {{"hpf", 1},   {"lpf", 2},   {"low_shelf", 3}, {"high_shelf", 4},
                                                    {"bell1", 5}, {"bell2", 6}, {"bell3", 7},     {"bell4", 8}};
    for (const auto& [prefix, band] : eq_bands) {
        int found = 0;
        for (const FaceControl& c : eq->controls) {
            if (std::string(c.key).rfind(std::string(prefix) + "_", 0) != 0) continue;
            CHECK(c.band == band);
            ++found;
        }
        CHECK(found >= 3);
    }
    CHECK(find(*eq, "output")->band == 0 && find(*eq, "mode")->band == 0);
    // The mastering console: four tone bands, each mid's frequency under its gain.
    const char* gains[] = {"low_gain", "lowmid_gain", "highmid_gain", "high_gain"};
    for (int i = 0; i < 4; ++i) {
        CHECK(find(*master, gains[i]) != nullptr && find(*master, gains[i])->band == i + 1);
        CHECK(std::string(master->controls[static_cast<std::size_t>(i)].key) == gains[i]);
    }
    const FaceControl* lm = find(*master, "lowmid_freq");
    const FaceControl* hm = find(*master, "highmid_freq");
    CHECK(lm != nullptr && lm->band == 2 && lm->column == 1 && hm != nullptr && hm->band == 3 && hm->column == 2);
    std::set<std::string> labels;
    int row0 = 0;
    for (const FaceControl& c : master->controls) {
        CHECK(labels.insert(c.label).second);
        if (c.row == 0) ++row0;
    }
    // A pinned control stands under a row-0 control that exists, in a row of pinned ones only.
    for (const FaceControl& c : master->controls) {
        if (c.column < 0) continue;
        CHECK(c.column < row0 && c.row == 1);
    }
    for (const FaceControl& c : master->controls) CHECK(c.row != 1 || c.column >= 0);
    return 0;
}

int racks() {
    CHECK(face_racks().size() == 43);
    std::set<std::string> products;
    for (const FaceRack& r : face_racks()) {
        const api::PluginInfo info = facecat::rack_entry(r);
        const Faceplate* f = faceplate_for(info);
        CHECK(f != nullptr && f->kind == "rack" && f->rack == &r && f->required.size() == r.controls.size() + r.detail.size());
        api::PluginInfo cut = info;
        cut.params.pop_back();
        CHECK(faceplate_for(cut) == nullptr);
        // The entry has one parameter more than the faceplate needs: the bundle's enable switch.
        CHECK(info.params.size() == r.controls.size() + r.detail.size() + 1);
        CHECK(products.insert(r.product).second);
        CHECK(r.units >= 2 && r.units <= 4);
        // A readout window names meters the processor itself declares.
        for (const char* id : {r.readout, r.bar, r.trigger})
            if (id[0] != '\0') CHECK(slurp_sources(r.native).find(std::string("\"") + id + "\"") != std::string::npos);
        CHECK((r.readout[0] == '\0') == (r.bar[0] == '\0'));
        // A big knob has its scale printed, the table's or the parameter's own values
        // (plugin_face_marks.h; test_face_values holds those), and a dial its values.
        for (const FaceControl& c : r.controls) {
            const std::size_t own = c.kind == FaceControlKind::BigKnob && c.marks.empty()
                                        ? face_marks(info, c.key).size() : c.marks.size();
            if (c.kind == FaceControlKind::BigKnob || c.kind == FaceControlKind::Dial) CHECK(own >= 4);
        }
        // A selector prints one position per step of its choice.
        for (const FaceControl& c : r.controls)
            if (c.kind == FaceControlKind::Selector || c.kind == FaceControlKind::Dial) CHECK(c.marks.size() >= 2);
    }
    // The equalizer and the units with a side-chain carry every
    // parameter of their processor: nothing of theirs is left to the generic
    // list alone (bypass is the panel's IN, quality the title strip's menu).
    for (const char* whole : {"eq", "gate", "compressor", "reverb", "limiter", "saturator", "cab"}) {
        const std::string source = slurp_sources(whole);
        const FaceRack* rack = nullptr;
        for (const FaceRack& r : face_racks())
            if (std::string(r.native) == whole) rack = &r;
        CHECK(rack != nullptr);
        std::set<std::string> carried = {"bypass", "quality"};
        for (const FaceControl& c : rack->controls) carried.insert(c.key);
        for (const FaceControl& c : rack->detail) carried.insert(c.key);
        for (const char* key : rack->variant_params) carried.insert(key);
        // Every parameter id the processor's kParams table names: {"id", "Name", Unit::... or helper("id", "Name"...
        std::size_t at = source.find("kParams[");
        CHECK(at != std::string::npos);
        const std::size_t end = source.find("};", at);
        const std::string table = source.substr(at, end - at);
        std::size_t q = 0;
        while ((q = table.find("\"", q)) != std::string::npos) {
            const std::size_t close = table.find("\"", q + 1);
            const std::string word = table.substr(q + 1, close - q - 1);
            // An id is the first string of an entry: after "{" or "(" and before a comma and a display name.
            const bool first = q > 0 && (table[q - 1] == '{' || table[q - 1] == '(');
            if (first && !word.empty() && carried.count(word) == 0) {
                std::fprintf(stderr, "FAIL %s (%s) does not carry the parameter \"%s\"\n", rack->product, whole,
                             word.c_str());
                return 1;
            }
            q = close + 1;
        }
    }
    for (const Faceplate& f : sonora::ui::faceplates()) {
        const std::string source = slurp_sources(f.native);
        CHECK(!source.empty());
        for (const std::string& key : f.required) {
            // A key a macro builds ("b1" "_threshold", the multiband's bands) is found as its prefix and its suffix.
            const std::size_t us = key.find('_');
            const bool built = us != std::string::npos && source.find("\"" + key.substr(0, us) + "\"") != std::string::npos &&
                               source.find("\"" + key.substr(us) + "\"") != std::string::npos;
            if (!built && source.find("\"" + key + "\"") == std::string::npos) {
                std::fprintf(stderr, "FAIL %s: plugins/native/%s has no parameter \"%s\"\n", f.product.c_str(),
                             f.native.c_str(), key.c_str());
                return 1;
            }
        }
    }
    return 0;
}

// A retired parameter (AS Finisher's sample-peak `ceiling`) has no control on
// the panel and is in the panel's covered list, so the list under the panel
// does not show it either. AS Tonal Trim's `match_level` is kept off the same
// way: how an old session keeps its level, not a control. No other rack.
int retired_not_listed() {
    for (const FaceRack& each : face_racks()) {
        const bool finisher = std::string(each.native) == "finisher";
        const bool trim = std::string(each.native) == "tonaltrim";
        const bool track = std::string(each.native) == "finisher_track";
        CHECK(each.retired.size() == (finisher || trim ? 2u : track ? 1u : 0u));
        for (const char* key : each.retired)
            for (const FaceControl& c : each.controls) CHECK(std::string(c.key) != key);
    }
    const FaceRack* fm = rack_of("finisher");
    CHECK(fm != nullptr && std::string(fm->retired[0]) == "ceiling");
    // The processor still declares the id: an old session's value has somewhere to load.
    CHECK(slurp_sources("finisher").find("\"ceiling\"") != std::string::npos);
    ClarityRig r(2, {facecat::rack_entry(*fm)});
    CHECK(r.open("mix", 1600, 900));
    r.show_panel(0);
    const QStringList covered = r.inserts.panelFaceSpec().value(k("covered")).toStringList();
    // The live ceiling is behind Advanced: listed, not covered.
    CHECK(covered.contains(k("ceiling")) && !covered.contains(k("ceiling_dbtp")));
    return 0;
}

}  // namespace faceplates

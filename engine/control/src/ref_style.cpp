// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ref_style.h"

#include <cmath>

#include "sonora/api/mix_assist.h"
#include "sonora/api/refx_style.h"
#include "sonora/mix_space_plan.h"

namespace sonora {

namespace {

bool in_range(double v, double lo, double hi) { return std::isfinite(v) && v >= lo && v <= hi; }

// Sonora Reverb's accepted ranges (space_reverb_setting), plus the unit
// intervals of SpaceStyle.
bool check(const RefStyleValues& v, std::string& why) {
    const struct {
        const char* name;
        double value, lo, hi;
    } rules[] = {{"decay_s", v.decay_s, 0.2, 20.0},        {"predelay_ms", v.predelay_ms, 0.0, 250.0},
                 {"size", v.size, 0.0, 1.0},               {"low_cut_hz", v.low_cut_hz, 20.0, 1000.0},
                 {"high_cut_hz", v.high_cut_hz, 1000.0, 20000.0}, {"width", v.width, 0.0, 1.0},
                 {"wet_db", v.wet_db, -60.0, 0.0}};
    for (const auto& r : rules)
        if (!in_range(r.value, r.lo, r.hi)) {
            why = std::string("reference style value ") + r.name + " is not a finite number in [" +
                  std::to_string(r.lo) + ", " + std::to_string(r.hi) + "]";
            return false;
        }
    return true;
}

}  // namespace

SpaceKind ref_style_kind(const RefStyleValues& v) {
    if (v.decay_s >= 2.0) return SpaceKind::BigSpace;
    if (v.decay_s >= 1.2) return SpaceKind::Plate;
    return SpaceKind::Other;
}

bool RefStyleStore::put(const std::string& tag, const RefStyleValues& v, std::string& why) {
    const std::string id = std::string(api::kRefxStylePrefix) + tag;
    if (!api::is_refx_style_id(id)) {
        why = "a reference style tag other than 1 to 27 lower-case letters, digits or '_'";
        return false;
    }
    if (!check(v, why)) return false;
    SpaceStyle st;
    st.id = id;
    st.name = "Reference " + tag;
    st.decay_s = v.decay_s;
    st.predelay_ms = v.predelay_ms;
    st.size = v.size;
    st.low_cut_hz = v.low_cut_hz;
    st.high_cut_hz = v.high_cut_hz;
    st.width = v.width;
    st.wet_db = v.wet_db;
    st.gated = false;
    st.kind = ref_style_kind(v);
    const std::lock_guard<std::mutex> lock(mutex_);
    for (SpaceStyle& s : styles_)
        if (s.id == id) {
            s = st;
            return true;
        }
    styles_.push_back(st);
    return true;
}

bool RefStyleStore::find(const std::string& id, SpaceStyle& out) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    for (const SpaceStyle& s : styles_)
        if (s.id == id) {
            out = s;
            return true;
        }
    return false;
}

std::vector<SpaceStyle> RefStyleStore::all() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return styles_;
}

void RefStyleStore::clear() {
    const std::lock_guard<std::mutex> lock(mutex_);
    styles_.clear();
}

bool register_ref_style(RefStyleStore& store, const std::string& argument, std::string& reply,
                        std::string& why) {
    api::RefStyleRegistration r;
    if (!api::decode_ref_style(argument, r, why)) return false;
    RefStyleValues v;
    v.decay_s = r.decay_s;
    v.predelay_ms = r.predelay_ms;
    v.size = r.size;
    v.low_cut_hz = r.low_cut_hz;
    v.high_cut_hz = r.high_cut_hz;
    v.width = r.width;
    v.wet_db = r.wet_db;
    if (!store.put(r.tag, v, why)) return false;
    reply = std::string(api::kRefxStylePrefix) + r.tag + " " + space_kind_name(ref_style_kind(v));
    return true;
}

std::vector<SpaceStyle> RefAwareStyles::styles() const {
    std::vector<SpaceStyle> v = LibrarySpaceStyles{}.styles();
    for (SpaceStyle& s : store_.all()) v.push_back(std::move(s));
    return v;
}

bool RefAwareStyles::find(const std::string& id, SpaceStyle& out) const {
    return LibrarySpaceStyles{}.find(id, out) || store_.find(id, out);
}

}  // namespace sonora

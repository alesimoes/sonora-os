// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <cstdint>

#include "click_bus_codec.h"
#include "sonora/model/click_bus.h"

namespace sonora::model {

std::string click_bus_problem(const ClickBus& c, std::uint16_t outputs, std::string& where) {
    if (!std::isfinite(c.gain_db) || c.gain_db < kClickSilentDb || c.gain_db > kClickMaxGainDb) {
        where = "click.gain_db";
        return "must be from " + std::to_string(static_cast<int>(kClickSilentDb)) + " to +" +
               std::to_string(static_cast<int>(kClickMaxGainDb)) + " dB";
    }
    if (c.hardware_width != 1 && c.hardware_width != 2) {
        where = "click.hardware_width";
        return "is 1 or 2";
    }
    if (c.hardware != kClickOnMaster && c.hardware + c.hardware_width > outputs) {
        where = "click.hardware";
        return "names an output past the last of " + std::to_string(outputs);
    }
    if (c.hardware == kClickOnMaster && c.hardware_width != 2) {
        where = "click.hardware_width";
        return "is only on a hardware route";
    }
    where.clear();
    return {};
}

namespace detail {

json::Value click_bus_value(const ClickBus& c) {
    json::Value v = json::Value::object();
    if (c.gain_db != 0.0f) v.set("gain_db", json::Value::number_float(c.gain_db));
    if (c.mute) v.set("mute", json::Value::boolean(true));
    if (c.hardware != kClickOnMaster) {
        v.set("hardware", json::Value::integer(c.hardware));
        if (c.hardware_width != 2) v.set("hardware_width", json::Value::integer(c.hardware_width));
    }
    return v;
}

std::string read_click_bus(const json::Value& v, ClickBus& c, std::string& where) {
    c = ClickBus{};
    if (!v.is_object()) {
        where.clear();
        return "must be an object";
    }
    for (const auto& m : v.members()) {
        if (m.first != "gain_db" && m.first != "mute" && m.first != "hardware" &&
            m.first != "hardware_width") {
            where = m.first;
            return "is not a key of the click";
        }
    }
    if (const json::Value* g = v.find("gain_db")) {
        where = "gain_db";
        if (!g->is_number() || !g->to_float(c.gain_db)) return "must be a number";
    }
    if (const json::Value* m = v.find("mute")) {
        where = "mute";
        if (!m->is_bool() || !m->as_bool()) return "is true, or left out";
        c.mute = true;
    }
    const json::Value* first = v.find("hardware");
    const json::Value* width = v.find("hardware_width");
    if (first == nullptr && width != nullptr) {
        where = "hardware_width";
        return "is only on a hardware route";
    }
    std::int64_t n = 0;
    if (first != nullptr) {
        where = "hardware";
        if (!first->is_number() || !first->to_int64(n) || n < 0 || n >= kClickOnMaster) {
            return "must be a device output number";
        }
        c.hardware = static_cast<std::uint16_t>(n);
    }
    if (width != nullptr) {
        where = "hardware_width";
        // 2 is the default and so never written.
        if (!width->is_number() || !width->to_int64(n) || n != 1) {
            return "is 1, or left out for a stereo route";
        }
        c.hardware_width = 1;
    }
    where.clear();
    return {};
}

}  // namespace detail
}  // namespace sonora::model

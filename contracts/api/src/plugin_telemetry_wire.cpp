// SPDX-License-Identifier: GPL-3.0-or-later
//
// PluginTelemetry on the wire (protocol 65, ADR-0057; the spectrum and the
// gain-reduction history from 95, ADR-0272). Its own file so wire.cpp does
// not grow, after engine_settings_wire.cpp: the layout is wire.cpp's (a
// type byte, then the fields little-endian), and the message is counts and
// floats only, so a small reader of its own is shorter than sharing one.
#include <cmath>
#include <cstring>
#include <string>

#include "sonora/api/plugin_graphs.h"
#include "sonora/api/wire.h"

namespace sonora::api::wire {

namespace {

class Writer {
public:
    explicit Writer(std::string& out) : out_(out) {
        out_.clear();
        out_.push_back(static_cast<char>(Type::PluginTelemetry));
    }
    void u32(uint32_t v) {
        for (int i = 0; i < 4; ++i) out_.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
    }
    void u64(uint64_t v) {
        for (int i = 0; i < 8; ++i) out_.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
    }
    void floats(const std::vector<float>& v) {
        u32(static_cast<uint32_t>(v.size()));
        for (float f : v) {
            uint32_t bits = 0;
            std::memcpy(&bits, &f, sizeof bits);
            u32(bits);
        }
    }

private:
    std::string& out_;
};

class Reader {
public:
    Reader(std::string_view in, std::string& error) : in_(in), error_(error) {}
    bool type() {
        if (in_.empty()) return fail("empty message");
        if (static_cast<uint8_t>(in_[0]) != static_cast<uint8_t>(Type::PluginTelemetry)) {
            return fail("message type " + std::to_string(static_cast<uint8_t>(in_[0])) +
                        " where type " + std::to_string(static_cast<uint8_t>(Type::PluginTelemetry)) +
                        " was expected");
        }
        pos_ = 1;
        return true;
    }
    bool u32(uint32_t& v) {
        if (in_.size() - pos_ < 4) return fail("message cut short");
        v = 0;
        for (int i = 0; i < 4; ++i) v |= uint32_t(static_cast<uint8_t>(in_[pos_ + i])) << (8 * i);
        pos_ += 4;
        return true;
    }
    bool u64(uint64_t& v) {
        uint32_t lo = 0, hi = 0;
        if (!u32(lo) || !u32(hi)) return false;
        v = uint64_t(lo) | (uint64_t(hi) << 32);
        return true;
    }
    // A count refused past `cap` before anything is reserved for it, then
    // that many finite floats.
    bool floats(std::vector<float>& v, std::size_t cap, const char* what) {
        uint32_t n = 0;
        if (!u32(n)) return false;
        if (n > cap) {
            return fail(std::string("a list of ") + std::to_string(n) + " " + what + ", over the cap of " +
                        std::to_string(cap));
        }
        v.resize(n);
        for (float& f : v) {
            uint32_t bits = 0;
            if (!u32(bits)) return false;
            std::memcpy(&f, &bits, sizeof f);
            if (!std::isfinite(f)) return fail(std::string("a value of ") + what + " that is not finite");
        }
        return true;
    }
    bool done() {
        if (pos_ != in_.size()) return fail(std::to_string(in_.size() - pos_) + " bytes left over");
        return true;
    }
    bool fail(const std::string& why) {
        error_ = why;
        return false;
    }

private:
    std::string_view in_;
    std::string& error_;
    std::size_t pos_ = 0;
};

bool spectrum_shape(const std::vector<float>& v) { return v.empty() || v.size() == kSpectrumBins; }

}  // namespace

bool encode(const PluginTelemetry& m, std::string& out, std::string& error) {
    if (m.meters.size() > kMaxPluginMeters || m.curves.size() > kMaxPluginCurves) {
        error = "telemetry of " + std::to_string(m.meters.size()) + " meters and " +
                std::to_string(m.curves.size()) + " curves, over the caps of " +
                std::to_string(kMaxPluginMeters) + " and " + std::to_string(kMaxPluginCurves);
        return false;
    }
    for (const auto& c : m.curves) {
        if (c.size() > kMaxCurvePoints) {
            error = "a curve of " + std::to_string(c.size()) + " points, over the cap of " +
                    std::to_string(kMaxCurvePoints);
            return false;
        }
    }
    if (!spectrum_shape(m.spectrum_pre) || !spectrum_shape(m.spectrum_post)) {
        error = "a spectrum of other than 0 or " + std::to_string(kSpectrumBins) + " bins";
        return false;
    }
    if (m.gr_history.size() > kGrHistoryPoints) {
        error = "a gain-reduction history of " + std::to_string(m.gr_history.size()) +
                " points, over the cap of " + std::to_string(kGrHistoryPoints);
        return false;
    }
    Writer w(out);
    w.u64(m.insert);
    w.u32(m.sequence);
    w.u32(m.meter_mask);
    w.floats(m.meters);
    w.u32(static_cast<uint32_t>(m.curves.size()));
    for (const auto& c : m.curves) w.floats(c);
    w.floats(m.spectrum_pre);
    w.floats(m.spectrum_post);
    w.floats(m.gr_history);
    return true;
}

bool decode(std::string_view bytes, PluginTelemetry& out, std::string& error) {
    Reader r(bytes, error);
    PluginTelemetry m;
    if (!r.type() || !r.u64(m.insert) || !r.u32(m.sequence) || !r.u32(m.meter_mask) ||
        !r.floats(m.meters, kMaxPluginMeters, "meters")) {
        return false;
    }
    const std::size_t meters = m.meters.size();
    if (meters < 32 && (m.meter_mask >> meters) != 0) {
        return r.fail("a meter mask naming a meter past the " + std::to_string(meters) + " sent");
    }
    uint32_t curves = 0;
    if (!r.u32(curves)) return false;
    if (curves > kMaxPluginCurves) {
        return r.fail("a list of " + std::to_string(curves) + " curves, over the cap of " +
                      std::to_string(kMaxPluginCurves));
    }
    m.curves.resize(curves);
    for (auto& c : m.curves) {
        if (!r.floats(c, kMaxCurvePoints, "curve points")) return false;
    }
    if (!r.floats(m.spectrum_pre, kSpectrumBins, "spectrum bins") ||
        !r.floats(m.spectrum_post, kSpectrumBins, "spectrum bins") ||
        !r.floats(m.gr_history, kGrHistoryPoints, "history points")) {
        return false;
    }
    if (!spectrum_shape(m.spectrum_pre) || !spectrum_shape(m.spectrum_post)) {
        return r.fail("a spectrum of other than 0 or " + std::to_string(kSpectrumBins) + " bins");
    }
    if (!r.done()) return false;
    out = std::move(m);
    return true;
}

}  // namespace sonora::api::wire

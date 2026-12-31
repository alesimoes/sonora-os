// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view's commands and BalanceSpectra on the wire (ADR-0419,
// protocol 135). Its own file, as plugin_telemetry_wire.cpp: the layout is
// wire.cpp's, a type byte and the fields little-endian in declaration order.
#include <cmath>
#include <cstring>
#include <string>
#include <utility>

#include "sonora/api/balance_analysis.h"
#include "sonora/api/wire.h"

namespace sonora::api {

std::string encode_balance_analysis(const SetBalanceAnalysis& set) {
    return set.enabled ? "on" : "off";
}

bool decode_balance_analysis(const std::string& text, SetBalanceAnalysis& out, std::string& why) {
    if (text != "on" && text != "off") {
        why = "balance.analysis.set takes on or off, not \"" + text + "\"";
        return false;
    }
    out.enabled = text == "on";
    return true;
}

CommandRequest balance_analysis_request(const SetBalanceAnalysis& set) {
    CommandRequest r;
    r.command = kCommandBalanceAnalysisSet;
    r.argument = encode_balance_analysis(set);
    return r;
}

CommandRequest balance_reset_request(const ResetBalanceAnalysis&) {
    CommandRequest r;
    r.command = kCommandBalanceAnalysisReset;
    return r;
}

namespace wire {

namespace {

void put_u32(std::string& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

void put_u64(std::string& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

void put_curve(std::string& out, const BalanceCurve& c) {
    for (const double p : c) {
        uint64_t bits = 0;
        std::memcpy(&bits, &p, sizeof bits);
        put_u64(out, bits);
    }
}

bool is_power(double p) { return std::isfinite(p) && p >= 0.0; }

bool curve_ok(const BalanceCurve& c) {
    for (const double p : c) {
        if (!is_power(p)) return false;
    }
    return true;
}

class Reader {
public:
    Reader(std::string_view in, std::string& error) : in_(in), error_(error) {}

    bool type() {
        if (in_.empty()) return fail("empty message");
        if (static_cast<uint8_t>(in_[0]) != static_cast<uint8_t>(Type::BalanceSpectra)) {
            return fail("not a BalanceSpectra message");
        }
        pos_ = 1;
        return true;
    }
    bool u32(uint32_t& v) {
        uint64_t wide = 0;
        if (!bytes(4, wide)) return false;
        v = static_cast<uint32_t>(wide);
        return true;
    }
    bool u64(uint64_t& v) { return bytes(8, v); }
    bool curve(BalanceCurve& c) {
        for (double& p : c) {
            uint64_t bits = 0;
            if (!u64(bits)) return false;
            std::memcpy(&p, &bits, sizeof p);
            if (!is_power(p)) return fail("a power that is negative or not finite");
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
    bool bytes(std::size_t n, uint64_t& v) {
        if (in_.size() - pos_ < n) return fail("a BalanceSpectra message cut short");
        v = 0;
        for (std::size_t i = 0; i < n; ++i) {
            v |= uint64_t{static_cast<uint8_t>(in_[pos_ + i])} << (8 * i);
        }
        pos_ += n;
        return true;
    }

    std::string_view in_;
    std::string& error_;
    std::size_t pos_ = 0;
};

std::string too_many(std::size_t n) {
    return "a list of " + std::to_string(n) + " balance sources, over the cap of " +
           std::to_string(kMaxBalanceSources);
}

}  // namespace

bool encode(const BalanceSpectra& m, std::string& out, std::string& error) {
    if (m.sources.size() > kMaxBalanceSources) {
        error = too_many(m.sources.size());
        return false;
    }
    bool ok = curve_ok(m.master);
    for (const BalanceSource& s : m.sources) ok = ok && curve_ok(s.power);
    if (!ok) {
        error = "a power that is negative or not finite";
        return false;
    }
    out.clear();
    out.push_back(static_cast<char>(Type::BalanceSpectra));
    put_u32(out, m.generation);
    put_u64(out, m.frames);
    put_u32(out, static_cast<uint32_t>(m.state));
    put_u32(out, m.dropped_blocks);
    put_curve(out, m.master);
    put_u32(out, static_cast<uint32_t>(m.sources.size()));
    for (const BalanceSource& s : m.sources) {
        put_u32(out, static_cast<uint32_t>(s.kind));
        put_u64(out, s.strip_id);
        put_curve(out, s.power);
    }
    return true;
}

bool decode(std::string_view bytes, BalanceSpectra& out, std::string& error) {
    Reader r(bytes, error);
    BalanceSpectra m;
    uint32_t state = 0;
    uint32_t count = 0;
    if (!r.type() || !r.u32(m.generation) || !r.u64(m.frames) || !r.u32(state)) return false;
    if (state > kLastBalanceState) return r.fail("a balance state of " + std::to_string(state));
    m.state = static_cast<BalanceState>(state);
    if (!r.u32(m.dropped_blocks) || !r.curve(m.master) || !r.u32(count)) return false;
    if (count > kMaxBalanceSources) return r.fail(too_many(count));
    m.sources.resize(count);
    for (BalanceSource& s : m.sources) {
        uint32_t kind = 0;
        if (!r.u32(kind)) return false;
        if (kind > kLastBalanceSourceKind) {
            return r.fail("a balance source kind of " + std::to_string(kind));
        }
        s.kind = static_cast<BalanceSourceKind>(kind);
        if (!r.u64(s.strip_id) || !r.curve(s.power)) return false;
    }
    if (!r.done()) return false;
    out = std::move(m);
    return true;
}

}  // namespace wire

}  // namespace sonora::api

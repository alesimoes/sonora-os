// SPDX-License-Identifier: GPL-3.0-or-later
//
// SetFile and FileSet's codec (ADR-0345). Small enough to read the bytes
// here rather than share host_control.cpp's Reader: the same rules, a short
// buffer, a wrong type byte, a bool other than 0 or 1, a block over its cap
// and trailing bytes refused.
#include "sonora/plugin/set_file.h"

#include <cstddef>

namespace sonora::plugin::control {

namespace {

void put_u32(std::string& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

void put_bytes(std::string& out, std::string_view b) {
    put_u32(out, static_cast<uint32_t>(b.size()));
    out.append(b.data(), b.size());
}

class Bytes {
public:
    Bytes(std::string_view b, std::string& error) : b_(b), error_(error) {}

    bool type(Type t) {
        if (!need(1, "type")) return false;
        const auto v = static_cast<uint8_t>(b_[at_++]);
        if (v == static_cast<uint8_t>(t)) return true;
        return fail("type byte " + std::to_string(v) + ", not " +
                    std::to_string(static_cast<unsigned>(t)));
    }
    bool u32(uint32_t& v, const char* what) {
        if (!need(4, what)) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) v |= uint32_t(static_cast<uint8_t>(b_[at_ + i])) << (8 * i);
        at_ += 4;
        return true;
    }
    bool boolean(bool& v, const char* what) {
        if (!need(1, what)) return false;
        const auto u = static_cast<uint8_t>(b_[at_++]);
        if (u > 1) return fail(std::string(what) + " is not a bool");
        v = u == 1;
        return true;
    }
    bool bytes(std::string& v, std::size_t cap, const char* what) {
        uint32_t n = 0;
        if (!u32(n, what)) return false;
        if (n > cap) {
            return fail(std::string(what) + " of " + std::to_string(n) +
                        " bytes, over the cap of " + std::to_string(cap));
        }
        if (!need(n, what)) return false;
        v.assign(b_.data() + at_, n);
        at_ += n;
        return true;
    }
    bool done() {
        if (at_ == b_.size()) return true;
        return fail(std::to_string(b_.size() - at_) + " trailing byte(s)");
    }
    bool fail(std::string why) {
        error_ = std::move(why);
        return false;
    }

private:
    bool need(std::size_t n, const char* what) {
        if (b_.size() - at_ >= n) return true;
        return fail(std::string(what) + ": short buffer");
    }

    std::string_view b_;
    std::string& error_;
    std::size_t at_ = 0;
};

bool absolute(std::string_view p) {
    if (!p.empty() && p[0] == '/') return true;
    const bool letter = p.size() >= 3 && ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z'));
    return letter && p[1] == ':' && (p[2] == '/' || p[2] == '\\');
}

}  // namespace

void encode(const SetFile& m, std::string& out) {
    out.clear();
    out.push_back(static_cast<char>(Type::SetFile));
    put_u32(out, m.request);
    put_u32(out, m.instance);
    put_bytes(out, m.slot);
    put_bytes(out, m.path);
}

void encode(const FileSet& m, std::string& out) {
    out.clear();
    out.push_back(static_cast<char>(Type::FileSet));
    put_u32(out, m.request);
    put_u32(out, m.instance);
    out.push_back(static_cast<char>(m.ok ? 1 : 0));
    put_bytes(out, m.text);
}

bool decode(std::string_view b, SetFile& m, std::string& error) {
    Bytes r(b, error);
    if (!r.type(Type::SetFile) || !r.u32(m.request, "request") || !r.u32(m.instance, "instance") ||
        !r.bytes(m.slot, kMaxKeyBytes, "slot") || !r.bytes(m.path, kMaxPathBytes, "path") ||
        !r.done()) {
        return false;
    }
    if (m.slot.empty()) return r.fail("slot is empty");
    if (m.slot.find('\0') != std::string::npos || m.path.find('\0') != std::string::npos) {
        return r.fail("slot or path holds a NUL");
    }
    if (!m.path.empty() && !absolute(m.path)) return r.fail("path is not absolute");
    return true;
}

bool decode(std::string_view b, FileSet& m, std::string& error) {
    Bytes r(b, error);
    if (!r.type(Type::FileSet) || !r.u32(m.request, "request") || !r.u32(m.instance, "instance") ||
        !r.boolean(m.ok, "ok") || !r.bytes(m.text, kMaxTextBytes, "text") || !r.done()) {
        return false;
    }
    if (m.ok != m.text.empty()) return r.fail(m.ok ? "ok with a reason" : "a refusal without a reason");
    return true;
}

}  // namespace sonora::plugin::control

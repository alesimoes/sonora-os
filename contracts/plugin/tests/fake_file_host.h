// SPDX-License-Identifier: GPL-3.0-or-later
//
// A host that honours SetFile (ADR-0345, wire 7) for one instance with
// scripted file slots: what the engine's SetFile path (slice F3) is tested
// against without a real plug-in. It answers every SetFile it accepts with
// a FileSet, and a refused load leaves the slot as it was.
#pragma once

#include "sonora/plugin/set_file.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sonora::plugin::testing {

class FakeFileHost {
public:
    enum class Exit { Running, Incompatible, Usage };

    struct Slot {
        std::string id;
        std::string extension;  // lower case, no dot; empty: any
        std::string path;       // empty: the default
    };

    explicit FakeFileHost(std::vector<Slot> slots, uint32_t wire_version = control::kHostWireVersion)
        : slots_(std::move(slots)), wire_(wire_version) {}

    // Non-empty: the next load fails with these words, as a plug-in would.
    void refuse_next(std::string why) { refusal_ = std::move(why); }

    // One engine message; a FileSet it answers is left in `reply`.
    Exit receive(std::string_view msg, std::string& reply) {
        reply.clear();
        if (exit_ != Exit::Running) return exit_;
        control::Type t{};
        if (!control::peek_type(msg, t) || !control::engine_to_host(t)) return exit_ = Exit::Usage;
        if (!hello_) {
            uint32_t w = 0;
            if (t != control::Type::EngineHello) return exit_ = Exit::Usage;
            if (!control::decode_wire_version(msg, w) || w != wire_) return exit_ = Exit::Incompatible;
            hello_ = true;
            return exit_;
        }
        if (t == control::Type::Load) loaded_ = true;
        if (t != control::Type::SetFile) return exit_;
        if (wire_ < 7 || !loaded_) return exit_ = Exit::Usage;
        control::SetFile m;
        std::string error;
        if (!control::decode(msg, m, error) || m.instance != 0) return exit_ = Exit::Usage;
        control::FileSet a;
        a.request = m.request;
        a.instance = m.instance;
        a.text = load(m.slot, m.path);
        a.ok = a.text.empty();
        control::encode(a, reply);
        return exit_;
    }

    const std::string& path(std::string_view slot) const {
        static const std::string none = "?";
        for (const Slot& s : slots_)
            if (s.id == slot) return s.path;
        return none;
    }

private:
    std::string load(const std::string& id, const std::string& path) {
        for (Slot& s : slots_) {
            if (s.id != id) continue;
            if (!path.empty() && !s.extension.empty() &&
                (path.size() <= s.extension.size() + 1 ||
                 path.compare(path.size() - s.extension.size() - 1, std::string::npos,
                              "." + s.extension) != 0)) {
                return "not a ." + s.extension + " file";
            }
            if (!path.empty() && !refusal_.empty()) {
                std::string why = std::move(refusal_);
                refusal_.clear();
                return why;
            }
            s.path = path;
            return {};
        }
        return "no file slot " + id;
    }

    std::vector<Slot> slots_;
    uint32_t wire_;
    bool hello_ = false;
    bool loaded_ = false;
    std::string refusal_;
    Exit exit_ = Exit::Running;
};

}  // namespace sonora::plugin::testing

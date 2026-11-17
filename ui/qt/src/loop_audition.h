// SPDX-License-Identifier: GPL-3.0-or-later
//
// Auditioning a loop through the engine (ADR-0260, protocol 88). The sound is
// the engine's preview voice; this is the panel's side of that conversation,
// without Qt, so a fake link tests every branch.
//
// The engine answers a start after it has decoded and stretched the file, so
// `playing()` is true from the send (the operator pressed Play) and goes
// false the moment a refusal, an end event or a stop says otherwise. A
// refusal is the engine's own words, held by the panel; nothing is ever shown
// as playing that the engine refused.
//
// The stretch is varispeed for now: the tempo follows, and so does the pitch.
// The OK reply carries no text, so this class says so itself when the ratio
// is outside the +-0.5 % that nobody hears.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "sonora/loops/loop_source.h"

namespace sonora::ui {

class EngineLoopAudition final : public loops::ILoopAudition {
public:
    struct Link {
        // The engine's Hello advertises loop.preview.
        std::function<bool()> available;
        // Queues an engine command; the reply comes back through onReply().
        std::function<std::uint64_t(const std::string& command, const std::string& argument)> send;
        // A message the operator must see, held by the panel.
        std::function<void(const std::string&)> held;
    };

    explicit EngineLoopAudition(Link link) : link_(std::move(link)) {}

    bool start(const loops::LoopEntry& entry, double session_bpm) override;
    void stop() override;
    bool playing() const override { return playing_; }
    std::string refusal() const override { return refusal_; }

    // The reply to the command start() sent (seq as send() returned it).
    void onReply(std::uint64_t seq, bool ok, const std::string& message);
    // api::EventKind::LoopPreviewEnded: why (api::LoopPreviewEnd) and the file.
    void onEnded(std::uint32_t why, const std::string& path);

    // Past this the tempo ratio is not a preview of the loop (api::kLoopPreview*Ratio).
    static constexpr double kMinRatio = 0.25;
    static constexpr double kMaxRatio = 4.0;
    // Below this a varispeed change is not worth a notice.
    static constexpr double kAudibleRatio = 0.005;

private:
    bool refuse(const std::string& why);

    Link link_;
    bool playing_ = false;
    std::uint64_t pending_seq_ = 0;
    std::string path_;
    std::string note_;  // said once the engine accepts: pitch follows the tempo
    std::string refusal_;
};

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Vocal Glue's Seat proposal as a PlanSource (ADR-0038, ADR-0312 §3): a
// report turned into ordinary insert, send and aux-bus operations as one plan
// = one undo step, every value visible, each block its own step the operator
// may untick (a send needs its aux bus; the plan's `needs` says so). No new
// operation type; nothing here touches audio.
//
//   - the vocal's chain: one `AddInsert` per proposal step, in slots after
//     the track's own;
//   - each new aux: `AddBus`, its plugin as an `AddInsert` on the bus, and
//     the vocal's `AddSend` into it at the send's level;
//   - each bed cut: an `eq` insert on that track, one bell, at most 3 dB;
//   - ducking, when proposed: a key aux the vocal sends to at unity, the
//     compressor on the named bus and `SetInsertKey` onto the key aux.
//
// A previous Vocal Glue insert on the vocal or on a cut track is replaced
// (the inserts carry kVocalGlueTag); inserts and buses it does not own stay,
// and a send slot or insert slot that is not free is said in the plan's
// notes. propose() refuses, with its reason, when there is no session, the
// vocal track is not in it, or the report is not a valid one.
#pragma once

#include <string>
#include <utility>

#include "sonora/analyze/vocal_glue_report.h"
#include "sonora/model/plan.h"

namespace sonora::analyze {

// Appended to the name of every insert a Vocal Glue plan adds: how a later
// plan finds and replaces its own.
constexpr const char* kVocalGlueTag = " (Vocal Glue)";

class VocalGluePlanner final : public model::PlanSource {
public:
    explicit VocalGluePlanner(SeatReport report) : report_(std::move(report)) {}

    bool propose(const model::Snapshot& at, model::Plan& out, std::string& error) override;

    const SeatReport& report() const { return report_; }

private:
    SeatReport report_;
};

}  // namespace sonora::analyze

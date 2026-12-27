// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dropouts of one real-time bounce (ADR-0306), gathered on the control
// thread: the marks the audio thread left in the master tap's ring (disk,
// tap) and the deltas of counters only another thread sees (backend xruns,
// the plug-in hosts' refused blocks), placed at the frame the roll had
// reached. The count is exact; the first api::kBounceMaxDropouts positions
// are kept, in file order.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/api/bounce_report.h"
#include "sonora/dropout_ring.h"

namespace sonora {

// Each returns a count that only rises while the bounce runs; read on the
// control thread. Unset is a source this engine does not have.
struct BounceDropoutSources {
    std::function<uint64_t()> xruns;          // the audio backend's
    std::function<uint64_t()> plugin_late;    // the hosts' refused and late blocks
};

class BounceDropoutCollector {
public:
    explicit BounceDropoutCollector(BounceDropoutSources sources = {});

    // Takes the sources' counts as the baseline and forgets the last bounce.
    void begin();
    // Drains `ring` and reads the sources; `reached` is the file frame the
    // roll had got to.
    void sample(DropoutRing& ring, uint64_t reached);

    uint32_t count() const { return count_; }
    const std::vector<api::BounceDropout>& dropouts() const { return dropouts_; }

private:
    void add(uint64_t frame, api::BounceDropoutKind kind, uint64_t times);

    BounceDropoutSources sources_;
    uint64_t xruns_seen_ = 0;
    uint64_t plugin_seen_ = 0;
    uint64_t ring_lost_seen_ = 0;
    uint32_t count_ = 0;
    std::vector<api::BounceDropout> dropouts_;
};

// The engine log's line for a bounce's end: the count, then each kept
// position as frame:kind. One line, no trailing newline.
std::string bounce_dropout_log_line(const std::string& relative_path, uint32_t count,
                                    const std::vector<api::BounceDropout>& dropouts);

}  // namespace sonora

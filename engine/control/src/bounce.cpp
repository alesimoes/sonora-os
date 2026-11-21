// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/bounce.h"

#include <algorithm>
#include <vector>

#include "bounce_range.h"
#include "bounce_render.h"
#include "bounce_sink.h"
#include "sonora/bounce_lossy.h"

namespace sonora {

using bounce_detail::OfflineTarget;
using bounce_detail::plan_range;
using bounce_detail::render_offline;
using bounce_detail::RangePlan;
using bounce_detail::Sink;
using bounce_detail::stem_of;

namespace {

class SinkTarget final : public OfflineTarget {
public:
    explicit SinkTarget(Sink& sink) : sink_(sink) {}
    bool add(const float* l, const float* r, std::size_t n, std::string& error) override {
        return sink_.add(l, r, n, error);
    }

private:
    Sink& sink_;
};

const model::Playlist* active_playlist(const model::TrackEdit& t) {
    for (const auto& p : t.playlists) {
        if (p->id == t.active_playlist) return p.get();
    }
    return nullptr;
}

bool any_active_insert(const model::Snapshot& s) {
    const auto any = [](const std::vector<model::Insert>& list) {
        for (const model::Insert& i : list) {
            if (i.active) return true;
        }
        return false;
    };
    for (const auto& t : s.edit->tracks) {
        if (any(t->inserts)) return true;
    }
    // A return's chain and the Master's play through a host too (ADR-0244).
    for (const model::Bus& b : s.edit->buses) {
        if (any(b.inserts)) return true;
    }
    return any(s.edit->master_inserts);
}

}  // namespace

model::Frames bounce_extent(const model::Snapshot& snapshot) {
    model::Frames end = 0;
    for (const auto& t : snapshot.edit->tracks) {
        if (t->kind != model::TrackKind::Audio) continue;
        const model::Playlist* pl = active_playlist(*t);
        if (pl == nullptr) continue;
        for (const model::Region& r : pl->regions) end = std::max(end, r.end());
    }
    return end;
}

bool bounce_check(const model::Snapshot& snapshot, const api::BounceOptions& opts,
                  std::string& error) {
    RangePlan range;
    if (!plan_range(snapshot, opts, range, error)) return false;
    if (opts.format == api::BounceFormat::Float32 &&
        (opts.file == api::BounceFile::Flac || opts.file == api::BounceFile::Aiff)) {
        error = std::string(opts.file == api::BounceFile::Flac ? "FLAC" : "AIFF") +
                " holds 16 or 24 bits, not 32-bit float";
        return false;
    }
    error = bounce_lossy_problem(opts);
    if (!error.empty()) return false;
    if (opts.mode == api::BounceMode::Offline && any_active_insert(snapshot)) {
        error = "offline bounce does not run plug-in inserts; bounce in real time instead";
        return false;
    }
    return true;
}

bool bounce_offline(const model::Snapshot& snapshot, const std::string& session_dir,
                    const api::BounceOptions& opts, const BounceHooks& hooks, BounceResult& out,
                    std::string& error) {
    out = BounceResult{};
    RangePlan range;
    if (!plan_range(snapshot, opts, range, error)) return false;
    const uint64_t start = range.start;
    // `opts.mode` is ignored here, so the insert refusal is not bounce_check's.
    if (any_active_insert(snapshot)) {
        error = "offline bounce does not run plug-in inserts; bounce in real time instead";
        return false;
    }

    Sink sink;
    if (!sink.open(session_dir, stem_of(snapshot, opts), snapshot.settings.sample_rate, opts,
                   start, "Bounce of " + snapshot.settings.name, error)) {
        return false;
    }
    SinkTarget target(sink);
    if (!render_offline(snapshot, session_dir, range, hooks, target, error)) {
        sink.abandon();
        return false;
    }
    return sink.finish(opts, out, error);
}

}  // namespace sonora

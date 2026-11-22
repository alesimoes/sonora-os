// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/bounce.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "bounce_range.h"
#include "bounce_offline_loop.h"
#include "bounce_sink.h"
#include "sonora/bounce_lossy.h"
#include "sonora/bounce_offline_inserts.h"

namespace sonora {

using bounce_detail::render_offline;
using bounce_detail::plan_range;
using bounce_detail::RangePlan;
using bounce_detail::Sink;
using bounce_detail::stem_of;

namespace {

// The bounce's file behind the render: opened once the render is ready,
// removed when it fails.
class SinkTarget final : public bounce_detail::OfflineTarget {
public:
    SinkTarget(Sink& sink, std::string dir, std::string stem, uint32_t rate,
               const api::BounceOptions& opts, uint64_t start, std::string description)
        : sink_(sink), dir_(std::move(dir)), stem_(std::move(stem)), rate_(rate), opts_(opts),
          start_(start), description_(std::move(description)) {}
    bool open(std::string& error) override {
        return sink_.open(dir_, stem_, rate_, opts_, start_, description_, error);
    }
    bool add(const float* l, const float* r, std::size_t n, std::string& error) override {
        return sink_.add(l, r, n, error);
    }
    void abandon() override { sink_.abandon(); }

private:
    Sink& sink_;
    std::string dir_, stem_;
    uint32_t rate_;
    const api::BounceOptions& opts_;
    uint64_t start_;
    std::string description_;
};

const model::Playlist* active_playlist(const model::TrackEdit& t) {
    for (const auto& p : t.playlists) {
        if (p->id == t.active_playlist) return p.get();
    }
    return nullptr;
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
                  std::string& error, const OfflineInsertsEnv* inserts) {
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
    if (opts.mode == api::BounceMode::Offline) {
        error = offline_inserts_problem(snapshot, inserts);
        if (!error.empty()) return false;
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
    error = offline_inserts_problem(snapshot, hooks.inserts);
    if (!error.empty()) return false;
    Sink sink;
    SinkTarget target(sink, session_dir, stem_of(snapshot, opts), snapshot.settings.sample_rate,
                      opts, start, "Bounce of " + snapshot.settings.name);
    if (!render_offline(snapshot, session_dir, range, hooks, target, error)) return false;
    return sink.finish(opts, out, error);
}

}  // namespace sonora

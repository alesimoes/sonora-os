// SPDX-License-Identifier: GPL-3.0-or-later
//
// Render in place, offline (ADR-0051, amendment 1): the track alone through
// render hosts of its own, on the bounce's loop (ADR-0305). The live roll
// failed a whole print for one block a plug-in delivered late, which a long
// track through heavy inserts always has; here every block is waited for.
#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "bounce_offline_loop.h"
#include "bounce_range.h"
#include "render_in_place_run.h"
#include "sonora/bounce.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/bounce_source.h"
#include "sonora/chain_width_walk.h"
#include "sonora/insert_shape.h"
#include "sonora/plugin/probe_record.h"
#include "sonora/render_in_place.h"
#include "sonora/session.h"

namespace sonora {

namespace {

// Whether an active insert makes the mono `track` stereo: the walk the
// render hosts are planned with (RenderHosting::plan_chain).
bool widens(const model::TrackEdit& track, const OfflineInsertsEnv& env) {
    if (track.channels != 1 || !env.record) return false;
    std::vector<const model::Insert*> active;
    for (const model::Insert& in : track.inserts) {
        if (in.active) active.push_back(&in);
    }
    std::sort(active.begin(), active.end(),
              [](const model::Insert* a, const model::Insert* b) { return a->slot < b->slot; });
    const WidthWalk walk =
        walk_chain_width(track.channels, active, [&env](const model::Insert& in, uint16_t w) {
            WalkProbe out;
            const plugin::probe::Record* r = env.record(render_host_id(in.plugin), w);
            if (r == nullptr || r->outcome == plugin::probe::Outcome::NotInstalled) {
                out.state = WalkProbe::State::Missing;
                return out;
            }
            out.shape = record_shape(*r);
            out.state = r->ok() ? WalkProbe::State::Ok : WalkProbe::State::Refused;
            return out;
        });
    return walk.widening != 0;
}

// The loop and its hosts speak of the bounce they were written for.
std::string in_render_words(std::string text) {
    const std::string theirs = "offline bounce ";
    if (text.compare(0, theirs.size(), theirs) == 0) text.replace(0, theirs.size(), "the render ");
    return text;
}

}  // namespace

model::Snapshot offline_print_snapshot(const model::Snapshot& snapshot, model::Id track) {
    model::Snapshot s = bounce_prefader_snapshot(snapshot, track);
    auto edit = std::make_shared<model::EditState>(*s.edit);
    // Alone, so the private session is as wide as this track and its disk
    // reader serves nothing else.
    edit->tracks.erase(std::remove_if(edit->tracks.begin(), edit->tracks.end(),
                                      [track](const auto& t) { return t->id != track; }),
                       edit->tracks.end());
    edit->vcas.clear();
    edit->folders.clear();
    edit->groups.clear();
    s.edit = std::move(edit);
    auto& mixes = s.mix.tracks;
    mixes.erase(std::remove_if(mixes.begin(), mixes.end(),
                               [track](const model::TrackMix& m) { return m.track != track; }),
                mixes.end());
    s.mix.bus.pan_law_db = 0.0f;
    return s;
}

bool offline_print_possible(const model::Snapshot& snapshot, const RenderRequest& request,
                            const OfflineInsertsEnv* env) {
    const model::TrackEdit* t = render_track_of(snapshot, request.track, nullptr);
    if (env == nullptr || t == nullptr || request.only_insert != 0) return false;
    for (const model::Insert& in : t->inserts) {
        if (in.active && in.key_bus != 0) return false;
    }
    return offline_inserts_problem(offline_print_snapshot(snapshot, request.track), env).empty();
}

std::string offline_print_refusal(const model::Snapshot& snapshot, const RenderRequest& request,
                                  const OfflineInsertsEnv& env, bool& to_stereo) {
    to_stereo = false;
    const model::TrackEdit* t = render_track_of(snapshot, request.track, nullptr);
    if (t == nullptr || t->kind != model::TrackKind::Audio) {
        return "no such audio track; nothing was rendered";
    }
    if (!widens(*t, env)) return {};
    if (request.kind == model::RenderKind::Commit) {
        to_stereo = true;
        return {};
    }
    return t->name + " is mono and a plug-in on it makes it stereo, which the track's own playlist "
           "cannot hold; use Commit, which prints it to a new stereo track. Nothing was rendered";
}

bool RenderInPlace::start_offline(const model::Snapshot& snapshot, const std::string& session_dir,
                                  const RenderRequest& request, std::string& error) {
    bool to_stereo = false;
    error = offline_print_refusal(snapshot, request, *offline_, to_stereo);
    if (!error.empty()) return false;
    if (request.end <= request.start) {
        error = "there is nothing to render: the range is empty";
        return false;
    }
    if (!offline_print_possible(snapshot, request, offline_.get())) {
        error = "this track cannot be rendered offline; nothing was rendered";
        return false;
    }
    std::size_t index = 0;
    const model::TrackEdit* track = render_track_of(snapshot, request.track, &index);
    auto run = std::make_unique<Run>();
    run->channels = to_stereo ? uint16_t{2}
                              : std::min<uint16_t>(2, std::max<uint16_t>(1, track->channels));
    run->length = static_cast<uint64_t>(request.end - request.start + request.tail);
    request_ = request;
    request_.to_stereo = to_stereo;
    basis_.track = snapshot.edit->tracks[index];
    basis_.bypass = insert_bypass(snapshot, *track);
    chain_misses_ = nullptr;
    run_ = std::move(run);
    cancel_.store(false);
    finished_.store(false);
    progress_.store(0.0);
    worker_ = std::thread(
        [this, print = offline_print_snapshot(snapshot, request.track), session_dir] {
            work_offline(print, session_dir);
        });
    return true;
}

void RenderInPlace::work_offline(const model::Snapshot& print, const std::string& session_dir) {
    // The print's file behind the loop: opened once every host is Ready.
    class Target final : public bounce_detail::OfflineTarget {
    public:
        Target(Run& run, const RenderRequest& request, const model::Snapshot& print,
               const std::string& dir)
            : run_(run), request_(request), print_(print), dir_(dir) {}
        bool open(std::string& error) override {
            return run_.open(dir_, request_, print_.edit->tracks.front()->name,
                             print_.settings.sample_rate, error);
        }
        bool add(const float* l, const float* r, std::size_t n, std::string& error) override {
            const float* frames = l;
            if (run_.channels == 2) {
                both_.resize(2 * n);
                for (std::size_t i = 0; i < n; ++i) {
                    both_[2 * i] = l[i];
                    both_[2 * i + 1] = r[i];
                }
                frames = both_.data();
            }
            if (run_.writer.write(frames, n)) return true;
            error = "cannot write " + run_.file + ": " + run_.writer.failure();
            return false;
        }
        void abandon() override { run_.discard(); }

    private:
        Run& run_;
        const RenderRequest& request_;
        const model::Snapshot& print_;
        const std::string& dir_;
        std::vector<float> both_;
    };

    Run& r = *run_;
    bounce_detail::RangePlan range;
    range.start = static_cast<uint64_t>(request_.start);
    range.end = range.start + r.length;
    const uint64_t preroll = uint64_t{print.settings.sample_rate} * kRenderPrerollMs / 1000;
    range.roll_from = range.start > preroll ? range.start - preroll : 0;
    BounceHooks hooks;
    hooks.cancel = &cancel_;
    hooks.inserts = offline_.get();
    // As the track plays (ADR-0386): the print replaces it.
    hooks.declick_frames = session_.config().playback.declick_frames;
    hooks.progress = [this](double f) { progress_.store(f, std::memory_order_relaxed); };
    Target target(r, request_, print, session_dir);
    std::string why;
    bool ok = bounce_detail::render_offline(print, session_dir, range, hooks, target, why);
    if (ok && (!r.writer.checkpoint() || !r.writer.close())) {
        ok = false;
        why = "cannot write " + r.file + ": " +
              (r.writer.failure().empty() ? "the disk refused it" : r.writer.failure());
    }
    if (cancel_.load(std::memory_order_relaxed)) {
        ok = false;
        r.cancelled = true;
        why = "the render was cancelled; nothing was changed";
    }
    if (ok) {
        r.result.frames = r.length;
    } else {
        r.error = in_render_words(why);
        r.discard();
    }
    finished_.store(true, std::memory_order_release);
}

}  // namespace sonora

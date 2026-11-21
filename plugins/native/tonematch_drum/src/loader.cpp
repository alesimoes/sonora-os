// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's control threads: loading the Timbre network with its
// eco fallback (ADR-0011 §3.5: a network over class E is never run at a
// lower quality; it is refused and the eco variant tried), prepare(), the
// "timbre" file slot and the status. Never called from render(); the amp's
// hand-over is what reaches the audio thread, and the network it replaces
// is freed here, on the next load (amp.h).
#include <chrono>
#include <thread>

#include "asset_read.h"
#include "tonematch_drum_impl.h"

namespace sonora::native::tonematch_drum {

namespace {

using P = tmd::Param;

const FileSlotInfo kTimbreSlot = {"timbre", "Tone Match Drum Timbre model", "nam"};

// As the amp's slot: a load that meets the previous one still being taken
// over waits for the audio thread's next block, 40 x 5 ms, then gives up.
constexpr int kBusyTries = 40;
constexpr int kBusyWaitMs = 5;

const char* const kEcoNote = "eco variant: the feather model is over class E on this machine";

}  // namespace

const FileSlotInfo& TonematchDrumImpl::slot(std::uint32_t) const noexcept { return kTimbreSlot; }

void TonematchDrumImpl::set_budget(Budget budget) {
    std::lock_guard<std::mutex> lock(load_mutex_);
    budget_ = budget;
    amp_->set_budget(amp::Budget{budget.p999_us * amp::kBudgetScale, budget.max_us * amp::kBudgetScale});
}

TonematchDrum::LoadResult TonematchDrumImpl::try_variants(std::string& message) {
    const int variant = static_cast<int>(param(index_of(P::TimbreVariant)));
    const ampcab::NamModel* order[2] = {nullptr, nullptr};
    if (variant == 3) {
        order[0] = eco_.get();
    } else if (variant >= 1) {
        order[0] = feather_.get();
        if (variant == 1) order[1] = eco_.get();
    }
    std::string refusals;
    for (const ampcab::NamModel* m : order) {
        if (m == nullptr) continue;
        std::string msg;
        const Amp::LoadResult r = amp_->load_nam(*m, msg);
        if (r == Amp::LoadResult::Busy) return LoadResult::Busy;
        if (r == Amp::LoadResult::Ok || r == Amp::LoadResult::Deferred) {
            playing_ = m == eco_.get() ? Variant::Eco : Variant::Feather;
            // A model at another rate (another latency) plays from the next
            // prepare(); that is a notice too.
            notice_ = r == Amp::LoadResult::Deferred ? msg : std::string();
            message = notice_;
            return LoadResult::Ok;
        }
        refusals += (refusals.empty() ? "" : "; eco variant: ") + msg;
    }
    if (amp_->clear_capture() == Amp::LoadResult::Busy) return LoadResult::Busy;
    playing_ = Variant::None;
    if (!refusals.empty()) notice_ = refusals;
    else if (variant == 0) notice_.clear();  // off by choice: status() says so, no notice
    else if (feather_ == nullptr && eco_ == nullptr) notice_.clear();
    else notice_ = variant == 3 ? "the Timbre model has no eco variant" : "the Timbre model has no feather variant";
    message = notice_;
    // Off by the owner's choice is not a refusal: the models stay for a
    // later "auto".
    if (variant == 0) return LoadResult::Ok;
    return feather_ == nullptr && eco_ == nullptr ? LoadResult::Ok : LoadResult::Refused;
}

TonematchDrum::LoadResult TonematchDrumImpl::install(std::shared_ptr<const ampcab::NamModel> feather,
                                                     std::shared_ptr<const ampcab::NamModel> eco,
                                                     std::string& message) {
    auto prev_feather = feather_;
    auto prev_eco = eco_;
    feather_ = std::move(feather);
    eco_ = std::move(eco);
    const LoadResult r = try_variants(message);
    if (r == LoadResult::Busy) {
        feather_ = std::move(prev_feather);
        eco_ = std::move(prev_eco);
    } else if (r == LoadResult::Refused) {
        feather_.reset();
        eco_.reset();
    }
    return r;
}

TonematchDrum::LoadResult TonematchDrumImpl::load_models(const ampcab::NamModel& feather, const ampcab::NamModel* eco,
                                                         std::string& message) {
    message.clear();
    std::lock_guard<std::mutex> lock(load_mutex_);
    return install(std::make_shared<const ampcab::NamModel>(feather),
                   eco != nullptr ? std::make_shared<const ampcab::NamModel>(*eco) : nullptr, message);
}

TonematchDrum::LoadResult TonematchDrumImpl::load_timbre(const tmd::PluginState& state,
                                                         const std::string& session_dir, std::string& message) {
    message.clear();
    if (!state.has_timbre) return clear_model();
    TimbreFiles files;
    std::string err;
    if (!read_timbre_asset(state.timbre, session_dir, files, err)) {
        std::lock_guard<std::mutex> lock(load_mutex_);
        // The owner's track still plays, clean: Timbre passes the input.
        if (amp_->clear_capture() == Amp::LoadResult::Busy) return LoadResult::Busy;
        feather_.reset();
        eco_.reset();
        playing_ = Variant::None;
        notice_ = "Timbre model not loaded: " + err;
        message = notice_;
        return LoadResult::Refused;
    }
    std::lock_guard<std::mutex> lock(load_mutex_);
    return install(std::move(files.feather), std::move(files.eco), message);
}

TonematchDrum::LoadResult TonematchDrumImpl::clear_model() {
    std::lock_guard<std::mutex> lock(load_mutex_);
    if (amp_->clear_capture() == Amp::LoadResult::Busy) return LoadResult::Busy;
    feather_.reset();
    eco_.reset();
    playing_ = Variant::None;
    notice_.clear();
    return LoadResult::Ok;
}

std::string TonematchDrumImpl::notice() const {
    std::lock_guard<std::mutex> lock(load_mutex_);
    return notice_;
}

Status TonematchDrumImpl::status() const {
    std::lock_guard<std::mutex> lock(load_mutex_);
    Status s;
    s.playing = playing_;
    s.has_eco = eco_ != nullptr;
    const amp::Status a = amp_->status();
    s.p999_us = a.p999_us;
    s.max_us = a.max_us;
    const int variant = static_cast<int>(param(index_of(P::TimbreVariant)));
    if (playing_ == Variant::None)
        s.text = !notice_.empty() ? notice_ : variant == 0 && feather_ != nullptr ? kTimbreOffText : kNoModelText;
    else if (playing_ == Variant::Eco && variant == 1)
        s.text = kEcoNote;
    else if (!notice_.empty())
        s.text = notice_;
    else
        s.text = playing_ == Variant::Eco ? "eco variant" : "feather model";
    return s;
}

bool TonematchDrumImpl::load(std::uint32_t index, const std::string& path, std::string& error) {
    if (index != 0) {
        error = "no such file slot";
        return false;
    }
    std::lock_guard<std::mutex> lock(file_mutex_);
    if (path.empty() && path_.empty()) return true;
    LoadResult r = LoadResult::Busy;
    std::string message;
    for (int attempt = 0; attempt < kBusyTries && r == LoadResult::Busy; ++attempt) {
        if (attempt > 0) std::this_thread::sleep_for(std::chrono::milliseconds(kBusyWaitMs));
        if (path.empty()) {
            r = clear_model();
            continue;
        }
        TimbreFiles files;
        std::string err;
        if (!read_timbre_file(path, files, err)) {
            std::lock_guard<std::mutex> l(load_mutex_);
            notice_ = "Timbre model not loaded: " + err;
            message = notice_;
            r = LoadResult::Refused;
            break;
        }
        std::lock_guard<std::mutex> l(load_mutex_);
        r = install(std::move(files.feather), std::move(files.eco), message);
    }
    if (r == LoadResult::Busy) {
        error = "the previous model is still being taken over; no audio is running to finish it";
        return false;
    }
    // A refused path stays in the slot: the state still names the asset and
    // the held notice says why it is not heard (missing model -> the input
    // passes with a message, never silence).
    path_ = path;
    if (r == LoadResult::Refused) {
        error = message;
        return false;
    }
    return true;
}

std::string TonematchDrumImpl::path(std::uint32_t) const {
    std::lock_guard<std::mutex> lock(file_mutex_);
    return path_;
}

bool TonematchDrumImpl::on_prepare() {
    std::lock_guard<std::mutex> lock(load_mutex_);
    const double rate = sample_rate();
    if (!amp_->prepare(rate, max_frames(), 1) || !shape_.prepare(rate, max_frames())) return false;
    // The amp re-times the network at the session's rate; refused there, or
    // the variant control moved since the load, the variants are tried again.
    const int variant = static_cast<int>(param(index_of(P::TimbreVariant)));
    const bool wrong_variant = (variant == 0 && playing_ != Variant::None) ||
                               (variant == 2 && playing_ == Variant::Eco) ||
                               (variant == 3 && playing_ == Variant::Feather) ||
                               (variant != 0 && playing_ == Variant::None && (feather_ || eco_));
    if ((playing_ != Variant::None && !amp_->status().loaded) || wrong_variant) {
        const std::string why = amp_->notice();
        std::string msg;
        if (try_variants(msg) == LoadResult::Refused && notice_.empty()) notice_ = why;
    }
    eq_.prepare(rate);
    jump_stages();
    const std::uint32_t ahead =
        static_cast<std::uint32_t>(tmd::latency_samples(params_state(), rate));
    ahead_len_ = ahead + 1;
    ahead_.assign(ahead_len_, 0.0f);
    ahead_pos_ = 0;
    mono_.assign(max_frames(), 0.0f);
    const std::uint32_t latency = amp_->latency() + ahead;
    dry_len_ = latency + 1;
    dry_.assign(static_cast<std::size_t>(channels()) * dry_len_, 0.0f);
    dry_pos_ = 0;
    set_latency(latency);
    return true;
}

}  // namespace sonora::native::tonematch_drum

// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match's control threads: loading a model with its eco fallback
// (ADR-0011 §3.5: a network over class E is never run at a lower quality,
// it is refused and the eco variant tried), prepare(), the "model" file
// slot and the status the faceplate and the report show. Never called from
// render(); the amp's hand-over is what reaches the audio thread, and the
// network it replaces is freed here, on the next load (amp.h).
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>

#include "sonora/tonematch/asset_store.h"
#include "tonematch_impl.h"

namespace tmc = ::sonora::tonematch;

namespace sonora::native::tonematch {

namespace {

// "eco" and "card" are the model's two companions (tonematch.h): the plugin
// fills them itself when a model is chosen, so a host that saves the state
// keeps all three files.
const FileSlotInfo kSlots[kSlotCount] = {
    {"model", "Tone Match model", "nam"},
    {"eco", "Tone Match eco variant (set with the model)", "nam"},
    {"card", "Tone Match model card (set with the model)", "json"},
};

// As the amp's slot: a load that meets the previous one still being taken
// over waits for the audio thread's next block, 40 x 5 ms, then gives up.
constexpr int kBusyTries = 40;
constexpr int kBusyWaitMs = 5;

const char* const kEcoNote = "eco variant: the model is over class E on this machine";

}  // namespace

const FileSlotInfo& TonematchImpl::slot(std::uint32_t index) const noexcept {
    return kSlots[std::min<std::uint32_t>(index, kSlotCount - 1)];
}

void TonematchImpl::set_playing(Variant v) {
    playing_ = v;
    heard_.store(v != Variant::None, std::memory_order_relaxed);
}

void TonematchImpl::set_budget(Budget budget) {
    std::lock_guard<std::mutex> lock(load_mutex_);
    budget_ = budget;
    amp_->set_budget(amp::Budget{budget.p999_us * amp::kBudgetScale, budget.max_us * amp::kBudgetScale});
}

Tonematch::LoadResult TonematchImpl::try_variants(std::string& message) {
    const int variant = static_cast<int>(param(kVariant));
    const ampcab::NamModel* order[2] = {nullptr, nullptr};
    if (variant == 2) {
        order[0] = eco_.get();
    } else {
        order[0] = model_.get();
        if (variant == 0) order[1] = eco_.get();
    }
    std::string refusals;
    for (int k = 0; k < 2; ++k) {
        if (order[k] == nullptr) continue;
        std::string msg;
        const Amp::LoadResult r = amp_->load_nam(*order[k], msg);
        if (r == Amp::LoadResult::Busy) return LoadResult::Busy;
        if (r == Amp::LoadResult::Ok || r == Amp::LoadResult::Deferred) {
            set_playing(order[k] == eco_.get() ? Variant::Eco : Variant::Model);
            // A deferred capture (another rate, another latency) plays from
            // the next prepare(); that is a notice too.
            notice_ = r == Amp::LoadResult::Deferred ? msg : std::string();
            message = notice_;
            return LoadResult::Ok;
        }
        refusals += (refusals.empty() ? "" : "; eco variant: ") + msg;
    }
    // Nothing playing means the amp holds nothing: clearing it again would
    // hand the audio thread an empty slot to take over, and with no audio
    // running (a state being restored) the next slot's load would be Busy.
    if (playing_ != Variant::None && amp_->clear_capture() == Amp::LoadResult::Busy) return LoadResult::Busy;
    set_playing(Variant::None);
    notice_ = refusals.empty() ? std::string(variant == 2 ? "the model has no eco variant" : kNoModelText) : refusals;
    message = notice_;
    return LoadResult::Refused;
}

Tonematch::LoadResult TonematchImpl::load_models(const ampcab::NamModel& model, const ampcab::NamModel* eco,
                                                 std::string& message) {
    message.clear();
    std::lock_guard<std::mutex> lock(load_mutex_);
    auto prev_model = model_;
    auto prev_eco = eco_;
    model_ = std::make_shared<const ampcab::NamModel>(model);
    eco_ = eco != nullptr ? std::make_shared<const ampcab::NamModel>(*eco) : nullptr;
    const LoadResult r = try_variants(message);
    if (r == LoadResult::Busy) {
        model_ = std::move(prev_model);
        eco_ = std::move(prev_eco);
    } else if (r == LoadResult::Refused) {
        model_.reset();
        eco_.reset();
    }
    return r;
}

Tonematch::LoadResult TonematchImpl::load_asset_file(const std::string& nam_path, std::string& message) {
    return load_asset_with(nam_path, tmc::asset_files(nam_path, {}, {}), message);
}

Tonematch::LoadResult TonematchImpl::load_asset_with(const std::string& nam_path, const tmc::AssetFiles& files,
                                                     std::string& message) {
    tmc::ToneModelAsset asset;
    std::string err;
    ampcab::NamModel model, eco;
    if (!tmc::asset_from_path(nam_path, asset, &err) ||
        !tmc::read_model(nam_path, asset.sha256, model, &err)) {
        std::lock_guard<std::mutex> lock(load_mutex_);
        notice_ = "model not loaded: " + err;
        message = notice_;
        return LoadResult::Refused;
    }
    std::string ignored;
    const bool has_eco =
        !files.eco_path.empty() && tmc::read_model(files.eco_path, files.eco_sha256, eco, &ignored);
    return load_models(model, has_eco ? &eco : nullptr, message);
}

Tonematch::LoadResult TonematchImpl::clear_model() {
    std::lock_guard<std::mutex> lock(load_mutex_);
    if (amp_->clear_capture() == Amp::LoadResult::Busy) return LoadResult::Busy;
    model_.reset();
    eco_.reset();
    set_playing(Variant::None);
    notice_.clear();
    return LoadResult::Ok;
}

bool TonematchImpl::load_cab_ir(const float* ir, std::size_t frames, double rate) {
    if (ir == nullptr || frames == 0) {
        has_ir_.store(false, std::memory_order_release);
        return true;
    }
    const Cab::LoadResult r = cab_->load_ir(ir, frames, rate);
    const bool ok = r == Cab::LoadResult::Ok || r == Cab::LoadResult::Truncated;
    if (ok) has_ir_.store(true, std::memory_order_release);
    return ok;
}

std::string TonematchImpl::notice() const {
    std::lock_guard<std::mutex> lock(load_mutex_);
    return notice_;
}

Status TonematchImpl::status() const {
    std::lock_guard<std::mutex> lock(load_mutex_);
    Status s;
    s.playing = playing_;
    s.has_eco = eco_ != nullptr;
    const amp::Status a = amp_->status();
    s.p999_us = a.p999_us;
    s.max_us = a.max_us;
    if (playing_ == Variant::None)
        s.text = notice_.empty() ? kNoModelText : notice_;
    else if (playing_ == Variant::Eco && static_cast<int>(param(kVariant)) == 0)
        s.text = kEcoNote;
    else if (!notice_.empty())
        s.text = notice_;
    else
        s.text = playing_ == Variant::Eco ? "eco variant" : "model";
    return s;
}

Tonematch::LoadResult TonematchImpl::attach_eco(const tmc::AssetFiles& files) {
    ampcab::NamModel eco;
    std::string ignored;
    if (!tmc::read_model(files.eco_path, files.eco_sha256, eco, &ignored)) return LoadResult::Refused;
    std::lock_guard<std::mutex> lock(load_mutex_);
    // No model kept: it was refused before its eco variant was known, and
    // the whole asset is loaded again (the caller).
    if (!model_) return LoadResult::Refused;
    eco_ = std::make_shared<const ampcab::NamModel>(std::move(eco));
    // The model is already handed to the audio thread: the variant is kept
    // for prepare()'s fallback and the amp is not loaded a second time.
    if (playing_ == Variant::Model && static_cast<int>(param(kVariant)) != 2) return LoadResult::Ok;
    std::string message;
    return try_variants(message);
}

bool TonematchImpl::load_model_slot(const std::string& path, std::string& error) {
    if (path.empty() && path_.empty()) return true;
    const tmc::AssetFiles files = tmc::asset_files(path, card_slot_, eco_slot_);
    LoadResult r = LoadResult::Busy;
    std::string message;
    for (int attempt = 0; attempt < kBusyTries && r == LoadResult::Busy; ++attempt) {
        if (attempt > 0) std::this_thread::sleep_for(std::chrono::milliseconds(kBusyWaitMs));
        r = path.empty() ? clear_model() : load_asset_with(path, files, message);
    }
    if (r == LoadResult::Busy) {
        error = "the previous model is still being taken over; no audio is running to finish it";
        return false;
    }
    // Refused, the slot keeps the path: the state still names the asset, and
    // the held notice says why it is not heard (plan §1.3: a missing model
    // loads the plugin bypassed with a message, never silence).
    path_ = path;
    used_ = files;
    if (path.empty()) eco_slot_.clear(), card_slot_.clear();
    if (r == LoadResult::Refused) {
        error = message;
        return false;
    }
    return true;
}

// A restored state gives the three slots one call at a time, in the host's
// order: a companion that arrives after its model completes it here, and one
// that arrives before is kept as a hint for load_model_slot().
bool TonematchImpl::load_companion_slot(std::uint32_t index, const std::string& path, std::string& error) {
    (index == kEcoSlot ? eco_slot_ : card_slot_) = path;
    if (path_.empty() || path.empty()) return true;
    const tmc::AssetFiles files = tmc::asset_files(path_, card_slot_, eco_slot_);
    const bool new_eco = !files.eco_path.empty() && used_.eco_path.empty();
    used_ = files;
    if (!new_eco) return true;
    LoadResult r = LoadResult::Busy;
    std::string message;
    for (int attempt = 0; attempt < kBusyTries && r == LoadResult::Busy; ++attempt) {
        if (attempt > 0) std::this_thread::sleep_for(std::chrono::milliseconds(kBusyWaitMs));
        r = attach_eco(files);
        if (r == LoadResult::Refused) r = load_asset_with(path_, files, message);
    }
    if (r == LoadResult::Ok) return true;
    error = r == LoadResult::Busy ? "the previous model is still being taken over; no audio is running to finish it"
                                  : message;
    return false;
}

bool TonematchImpl::load(std::uint32_t index, const std::string& path, std::string& error) {
    if (index >= kSlotCount) {
        error = "no such file slot";
        return false;
    }
    std::lock_guard<std::mutex> lock(file_mutex_);
    return index == kModelSlot ? load_model_slot(path, error) : load_companion_slot(index, path, error);
}

// The companions are reported where they were found, so a host that saves
// the state copies them with the model.
std::string TonematchImpl::path(std::uint32_t index) const {
    std::lock_guard<std::mutex> lock(file_mutex_);
    if (index == kModelSlot) return path_;
    if (index == kEcoSlot) return used_.eco_path;
    return index == kCardSlot ? used_.card_path : std::string();
}

void TonematchImpl::size_buffers(std::uint32_t latency) {
    mono_.assign(max_frames(), 0.0f);
    cabbed_.assign(max_frames(), 0.0f);
    dry_len_ = latency + 1;
    dry_.assign(static_cast<std::size_t>(channels()) * dry_len_, 0.0f);
    dry_pos_ = 0;
    pass_in_.assign(static_cast<std::size_t>(channels()) * max_frames(), 0.0f);
    pass_line_.assign(static_cast<std::size_t>(channels()) * dry_len_, 0.0f);
}

bool TonematchImpl::on_prepare() {
    std::lock_guard<std::mutex> lock(load_mutex_);
    const double rate = sample_rate();
    if (!amp_->prepare(rate, max_frames(), 1) || !cab_->prepare(rate, max_frames(), 1)) return false;
    // The amp re-times the network at the session's rate; refused there
    // (a slower rate pair, a busier machine), the eco variant is tried.
    if (playing_ != Variant::None && !amp_->status().loaded) {
        const std::string why = amp_->notice();
        std::string msg;
        if (playing_ == Variant::Model && eco_ && static_cast<int>(param(kVariant)) == 0 &&
            amp_->load_nam(*eco_, msg) == Amp::LoadResult::Ok) {
            set_playing(Variant::Eco);
            notice_.clear();
        } else {
            set_playing(Variant::None);
            notice_ = why.empty() ? msg : why;
        }
    }
    gate_.prepare(rate);
    eq_.prepare(rate);
    for (auto& g : pass_gate_) g.prepare(rate);
    for (auto& e : pass_eq_) e.prepare(rate);
    jump_eq();
    // As the amp's hand-over fades: a model arriving or leaving while the
    // audio runs moves between the two paths over this long.
    pass_step_ = 1.0 / std::max(1.0, amp::kFadeMs * 1e-3 * rate);
    pass_ = playing_ == Variant::None ? 1.0 : 0.0;
    const std::uint32_t latency = amp_->latency() + cab_->latency();
    size_buffers(latency);
    set_latency(latency);
    return true;
}

}  // namespace sonora::native::tonematch

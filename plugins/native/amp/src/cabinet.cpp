// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp's one cabinet: a head's, and the input's with "head_on" off. The
// shape is CabStage with AS Cab's cuts behind it; "cab_box" off the shape is
// AS Cab itself (the loaded or built-in response, or one of the older six),
// so what AS Cab played is played to the sample.
#include <algorithm>
#include <chrono>
#include <thread>

#include "amp_impl.h"
#include "heads/head_rig.h"

namespace sonora::native::amp {

namespace {

// As AS Cab: a load that meets the previous one waits for the audio thread.
constexpr int kBusyTries = 40;
constexpr int kBusyWaitMs = 5;
// The cuts follow their knobs in steps of this many samples, as in AS Cab.
constexpr std::uint32_t kCutChunk = 32;

}  // namespace

const char* AmpImpl::start_cabinet(const cabinets::Rig& r) {
    const auto choice = [this](std::uint32_t id) { return static_cast<std::uint32_t>(value(id)); };
    const std::uint32_t box = choice(kCabBox);
    low_moved_ = high_moved_ = false;
    if (box == kBoxShape) {
        const cab::CabSetup setup = cab_setup(r, choice(kCabPosition), value(kCabDistance), value(kCabMicOn) >= 0.5f);
        if (!cab_.prepare(setup, sample_rate(), channels())) return cab_.error();
        cuts_.prepare(sample_rate());
        cuts_.set(value(kCabLowCut), value(kCabHighCut), 0);
        cab_active_ = true;
        return nullptr;
    }
    auto next = make_cab_builtin();
    next->set_param(cab::kCabinet, static_cast<float>(box - kBoxOwn));
    next->set_param(cab::kMic, static_cast<float>(older_mic(choice(kCabMic))));
    next->set_param(cab::kPosition, value(kCabPosition));
    next->set_param(cab::kLowCut, value(kCabLowCut));
    next->set_param(cab::kHighCut, value(kCabHighCut));
    next->set_param(cab::kTrim, value(kCabTrim));
    next->set_param(cab::kNormalise, value(kCabNormalise));
    // Before its prepare() a cabinet keeps what it is given.
    if (!ir_.empty()) (void)next->load_ir(ir_.data(), ir_.size(), ir_rate_);
    if (!next->prepare(sample_rate(), max_frames(), channels())) return "the cabinet could not be prepared";
    box_ = std::move(next);
    cab_active_ = true;
    return nullptr;
}

void AmpImpl::move_cut(std::uint32_t index, bool jump) noexcept SONORA_RT {
    if (!box_) return;  // cab_'s cuts read the smoothers
    const bool low = index == kCabLowCut;
    if (jump) box_->set_param(low ? cab::kLowCut : cab::kHighCut, value(index));
    else (low ? low_moved_ : high_moved_) = true;
}

void AmpImpl::play_cabinet(float* const* io, std::uint32_t frames) noexcept SONORA_RT {
    const std::uint32_t chs = channels();
    float* at[kMaxChannels] = {io[0], io[chs - 1]};
    if (box_) {
        ParamEvent events[2];
        std::uint32_t count = 0;
        if (low_moved_) events[count++] = {0, cab::kLowCut, value(kCabLowCut)};
        if (high_moved_) events[count++] = {0, cab::kHighCut, value(kCabHighCut)};
        low_moved_ = high_moved_ = false;
        const float* in[kMaxChannels] = {at[0], at[1]};
        const AudioBuffers buffers{in, at, nullptr, chs, 0, frames};
        box_->process(buffers, events, count, Transport{});
        return;
    }
    cab_.process(at, frames);
    for (std::uint32_t done = 0; done < frames;) {
        const std::uint32_t n = std::min(kCutChunk, frames - done);
        cuts_.set(smoother(kCabLowCut).advance(n), smoother(kCabHighCut).advance(n), n);
        if (cuts_.active()) cuts_.process(at, chs, done, n);
        done += n;
    }
}

void AmpImpl::reset_cabinet() noexcept SONORA_RT {
    if (box_) {
        box_->reset();
        return;
    }
    cab_.reset();
    cuts_.reset();
}

void AmpImpl::rest_cabinet() noexcept SONORA_RT {
    if (cab_active_ && !head_active_ && switch_.plain()) reset_cabinet();
}

void AmpImpl::idle_cabinet() noexcept SONORA_RT {
    if (box_ && !head_active_) box_->take_pending();
}

Amp::LoadResult AmpImpl::load_ir(const float* ir, std::size_t frames, double ir_rate) {
    // What AS Cab accepts, asked of one with nothing to build.
    const auto probe = make_cab();
    if (probe->load_ir(ir, frames, ir_rate) == Cab::LoadResult::Invalid) return LoadResult::Refused;
    std::lock_guard<std::mutex> lock(load_mutex_);
    if (box_) {
        const Cab::LoadResult r = box_->load_ir(ir, frames, ir_rate);
        if (r == Cab::LoadResult::Busy) return LoadResult::Busy;
        if (r == Cab::LoadResult::Invalid) return LoadResult::Refused;
    }
    ir_.assign(ir, ir + frames);
    ir_rate_ = ir_rate;
    return LoadResult::Ok;
}

Amp::LoadResult AmpImpl::clear_ir() {
    std::lock_guard<std::mutex> lock(load_mutex_);
    if (box_ && box_->clear_ir() == Cab::LoadResult::Busy) return LoadResult::Busy;
    ir_.clear();
    ir_rate_ = 0.0;
    return LoadResult::Ok;
}

bool AmpImpl::load_ir_file(const std::string& path, std::string& error) {
    if (path.empty() && ir_path_.empty()) return true;
    std::vector<float> mono;
    double rate = 0.0;
    if (!path.empty() && !ir_reader_(path, mono, rate, error)) return false;
    LoadResult r = LoadResult::Busy;
    for (int attempt = 0; attempt < kBusyTries && r == LoadResult::Busy; ++attempt) {
        if (attempt > 0) std::this_thread::sleep_for(std::chrono::milliseconds(kBusyWaitMs));
        r = path.empty() ? clear_ir() : load_ir(mono.data(), mono.size(), rate);
    }
    if (r == LoadResult::Busy) {
        error = "the previous response is still being taken over; no audio is running to finish it";
        return false;
    }
    if (r == LoadResult::Refused) {
        error = "not a usable impulse response";
        return false;
    }
    ir_path_ = path;
    return true;
}

}  // namespace sonora::native::amp

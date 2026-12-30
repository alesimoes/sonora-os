// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/alsa_device_set.h"

#include <algorithm>
#include <atomic>
#include <array>
#include <chrono>

#include "alsa_set_stream.h"
#include "sonora/alsa_card.h"

namespace sonora {
namespace {

using backend::DeviceInfo;
using backend::DeviceState;

// A master with no period for this long has stopped for good: the same
// bound a single ALSA device is held to.
constexpr uint64_t kStallNs = 2'000'000'000;

uint64_t steady_ns() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

bool offers(const alsa::CardInfo& card, uint32_t rate) {
    return card.rates.empty() || std::find(card.rates.begin(), card.rates.end(), rate) != card.rates.end();
}

}  // namespace

std::string printable_unit_key(const std::string& raw) {
    std::string out = raw;
    for (char& c : out) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = '@';
    }
    return out;
}

struct AlsaDeviceSet::Impl {
    Options options;
    std::unique_ptr<alsa::System> system;
    UnitKeyOf key_of;

    // Fixed from open(); read by any thread through the accessors.
    std::array<std::unique_ptr<alsa_set::SetStream>, backend::kMaxDevices> streams;
    std::array<std::string, backend::kMaxDevices> cards;
    // Atomic, and the xrun counts outside the streams: other threads read
    // xruns() while close_all() destroys them.
    std::atomic<uint32_t> count{0};
    std::array<std::atomic<uint32_t>, backend::kMaxDevices> xrun_counts{};
    uint32_t rate = 0;
    uint32_t period = 0;
    bool active = false;
    uint64_t activated_ns = 0;
    std::string open_error;

    struct Present {
        DeviceInfo info;
        alsa::CardInfo card;
    };

    std::vector<Present> present() {
        std::vector<Present> out;
        if (!system) return out;
        for (const alsa::CardInfo& c : system->cards()) {
            if (c.capture_channels == 0 || c.playback_channels == 0) continue;
            if (options.usb_only && !c.usb) continue;
            const std::string key = key_of(c);
            if (!backend::unit_key_problem(key).empty()) continue;
            Present p;
            p.card = c;
            p.info.id.unit_key = key;
            p.info.in_channels = c.capture_channels;
            p.info.out_channels = c.playback_channels;
            p.info.sample_rate = offers(c, options.rate) ? options.rate : c.rates.front();
            // What this backend adds, converters and USB excluded: the
            // fallback until ADR-0019 measures the unit.
            p.info.reported_in_latency = options.period_frames;
            p.info.reported_out_latency = options.period_frames * options.periods;
            out.push_back(std::move(p));
        }
        std::sort(out.begin(), out.end(),
                  [](const Present& a, const Present& b) { return a.info.id < b.info.id; });
        // Two cards claiming one key are one unit as far as anyone could
        // name it: neither can be told apart, so neither is offered.
        for (std::size_t i = 0; i + 1 < out.size();) {
            if (out[i].info.id == out[i + 1].info.id) {
                const backend::DeviceId dup = out[i].info.id;
                out.erase(std::remove_if(out.begin(), out.end(),
                                         [&](const Present& p) { return p.info.id == dup; }),
                          out.end());
            } else {
                ++i;
            }
        }
        if (out.size() > backend::kMaxDevices) out.resize(backend::kMaxDevices);
        for (std::size_t i = 0; i < out.size(); ++i) out[i].info.display_index = static_cast<uint32_t>(i + 1);
        return out;
    }

    void close_all() noexcept {
        for (auto& s : streams) {
            if (s) s->stop();
        }
        for (auto& s : streams) s.reset();
        for (auto& x : xrun_counts) x.store(0, std::memory_order_release);
        for (auto& c : cards) c.clear();
        count = 0;
        period = 0;
        active = false;
    }

    // Opens one card; the stream, or null with `error` naming the interface.
    std::unique_ptr<alsa_set::SetStream> open_one(const Present& p, uint32_t index,
                                                  uint32_t required_rate, std::string& error) {
        alsa::DuplexRequest req;
        req.capture_pcm = p.card.capture_pcm;
        req.playback_pcm = p.card.playback_pcm;
        req.rate = required_rate;
        req.in_channels = p.card.capture_channels;
        req.out_channels = p.card.playback_channels;
        req.period_frames = options.period_frames;
        req.periods = options.periods;
        const std::string name = "Interface " + std::to_string(p.info.display_index);
        auto dev = system->make_duplex();
        alsa::DuplexInfo got;
        std::string why;
        if (!dev->open(req, got, why)) {
            error = "cannot open " + name + " (card " + p.card.id + "): " + why;
            return nullptr;
        }
        if (got.rate != required_rate) {
            error = name + " runs at " + std::to_string(got.rate) + " Hz, not the session's " +
                    std::to_string(required_rate) + " Hz";
            return nullptr;
        }
        return std::make_unique<alsa_set::SetStream>(std::move(dev), got, index, options.rt_priority,
                                                     xrun_counts[index]);
    }
};

AlsaDeviceSet::AlsaDeviceSet(const Options& options)
    : AlsaDeviceSet(options, alsa::make_system(), [](const alsa::CardInfo& c) {
          return printable_unit_key(drivers::alsa_card_unit(c.id));
      }) {}

AlsaDeviceSet::AlsaDeviceSet(const Options& options, std::unique_ptr<alsa::System> system,
                             UnitKeyOf key_of)
    : impl_(std::make_unique<Impl>()) {
    impl_->options = options;
    impl_->system = std::move(system);
    impl_->key_of = std::move(key_of);
}

AlsaDeviceSet::~AlsaDeviceSet() {
    deactivate();
    impl_->close_all();
}

std::vector<DeviceInfo> AlsaDeviceSet::enumerate() {
    std::vector<DeviceInfo> out;
    for (const Impl::Present& p : impl_->present()) out.push_back(p.info);
    return out;
}

bool AlsaDeviceSet::open(const backend::DeviceSetConfig& config, backend::ProcessCallback& master,
                         const std::vector<backend::DeviceStream*>& followers, std::string& error) {
    Impl& d = *impl_;
    if (d.active) {
        error = "the interfaces are running; deactivate them first";
        return false;
    }
    // A set deactivated is opened again (a new master, a new activation).
    d.close_all();
    if (!d.system) {
        error = "this build has no ALSA support (libasound was not found at build time)";
        return false;
    }
    if (followers.size() != config.followers.size()) {
        error = "one stream per follower interface is needed";
        return false;
    }
    const std::vector<Impl::Present> present = d.present();
    std::vector<DeviceInfo> infos;
    for (const Impl::Present& p : present) infos.push_back(p.info);
    error = backend::device_set_config_problem(infos, config);
    if (!error.empty()) return false;

    std::vector<backend::DeviceId> order{config.master};
    order.insert(order.end(), config.followers.begin(), config.followers.end());
    for (uint32_t i = 0; i < order.size(); ++i) {
        const Impl::Present* p = nullptr;
        for (const Impl::Present& q : present) {
            if (q.info.id == order[i]) p = &q;
        }
        auto stream = d.open_one(*p, i, config.required_rate, error);
        if (stream && i > 0 && stream->info().period_frames != d.streams[0]->info().period_frames) {
            error = "Interface " + std::to_string(p->info.display_index) + " runs " +
                    std::to_string(stream->info().period_frames) + "-frame periods, the clock master " +
                    std::to_string(d.streams[0]->info().period_frames);
            stream.reset();
        }
        if (!stream) {
            d.close_all();
            return false;
        }
        stream->bind(i == 0 ? &master : nullptr, i == 0 ? nullptr : followers[i - 1]);
        d.streams[i] = std::move(stream);
        d.cards[i] = p->card.id;
        d.count = i + 1;
    }
    d.rate = config.required_rate;
    d.period = d.streams[0]->info().period_frames;
    return true;
}

bool AlsaDeviceSet::activate(std::string& error) {
    Impl& d = *impl_;
    if (d.count == 0) {
        error = "the interfaces are not open";
        return false;
    }
    if (d.active) return true;
    // Followers first: their rings are filling by the master's first period.
    for (uint32_t k = d.count; k-- > 0;) {
        std::string why;
        if (!d.streams[k]->start(why)) {
            error = "cannot start Interface " + std::to_string(k + 1) + " (card " + d.cards[k] + "): " + why;
            for (auto& s : d.streams) {
                if (s) s->stop();
            }
            return false;
        }
    }
    d.active = true;
    d.activated_ns = steady_ns();
    return true;
}

void AlsaDeviceSet::deactivate() noexcept {
    Impl& d = *impl_;
    // The master first, so no follower period lands after the engine's last.
    for (uint32_t k = 0; k < d.count; ++k) {
        if (d.streams[k]) d.streams[k]->stop();
    }
    d.active = false;
}

uint32_t AlsaDeviceSet::device_count() const { return impl_->count; }

uint32_t AlsaDeviceSet::sample_rate() const { return impl_->rate; }

uint32_t AlsaDeviceSet::buffer_frames() const { return impl_->active ? impl_->period : 0; }

uint64_t AlsaDeviceSet::frames(uint32_t device) const noexcept {
    return device < impl_->count ? impl_->streams[device]->frames() : 0;
}

uint32_t AlsaDeviceSet::xruns(uint32_t device) const noexcept {
    return device < impl_->count ? impl_->xrun_counts[device].load(std::memory_order_acquire) : 0;
}

DeviceState AlsaDeviceSet::state(uint32_t device) const noexcept {
    return device < impl_->count ? impl_->streams[device]->state() : DeviceState::Closed;
}

bool AlsaDeviceSet::fatal() const {
    const Impl& d = *impl_;
    if (d.count == 0) return false;
    if (d.streams[0]->state() == DeviceState::Gone) return true;
    if (!d.active) return false;
    const uint64_t last = d.streams[0]->last_period_ns();
    const uint64_t since = last != 0 ? last : d.activated_ns;
    const uint64_t now = steady_ns();
    return now > since && now - since > kStallNs;
}

std::string AlsaDeviceSet::fatal_reason() const {
    const Impl& d = *impl_;
    if (d.count == 0) return {};
    if (d.streams[0]->state() == DeviceState::Gone) {
        return "the clock master interface (card " + d.cards[0] + ") was unplugged or failed";
    }
    if (fatal()) return "the clock master interface (card " + d.cards[0] + ") stopped delivering periods";
    return {};
}

std::string AlsaDeviceSet::card_of(uint32_t device) const {
    return device < impl_->count ? impl_->cards[device] : std::string();
}

}  // namespace sonora

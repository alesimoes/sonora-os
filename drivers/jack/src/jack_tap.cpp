// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/jack_tap.h"

#include <jack/jack.h>

#include <algorithm>
#include <atomic>
#include <utility>
#include <vector>

#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora {

namespace {

// The reader's scratch, sized once: read() hands out at most this per call.
constexpr std::size_t kReadChunk = 4096;

}  // namespace

struct JackTap::Impl {
    Options opts;
    jack_client_t* client = nullptr;
    jack_port_t* in_left = nullptr;
    jack_port_t* in_right = nullptr;
    std::unique_ptr<RingBuffer<float>> left;
    std::unique_ptr<RingBuffer<float>> right;
    std::vector<float> scratch_left;
    std::vector<float> scratch_right;
    uint32_t rate = 0;
    std::atomic<uint64_t> dropped{0};
    std::atomic<bool> server_gone{false};

    // The whole block or none of it, so left and right stay aligned. A full
    // ring is the reader's lag: counted, never waited on.
    static int process_cb(jack_nframes_t nframes, void* arg) noexcept SONORA_RT {
        Impl* self = static_cast<Impl*>(arg);
        const float* l = static_cast<const float*>(jack_port_get_buffer(self->in_left, nframes));
        const float* r = static_cast<const float*>(jack_port_get_buffer(self->in_right, nframes));
        if (self->left->write_space() < nframes || self->right->write_space() < nframes) {
            self->dropped.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
        self->left->write(l, nframes);
        self->right->write(r, nframes);
        return 0;
    }

    static void shutdown_cb(void* arg) {
        static_cast<Impl*>(arg)->server_gone.store(true, std::memory_order_release);
    }

    void close() {
        if (client == nullptr) return;
        jack_deactivate(client);
        jack_client_close(client);
        client = nullptr;
        in_left = in_right = nullptr;
    }

    void join(jack_port_t* input, const std::string& source) {
        if (jack_port_connected(input) > 0) return;
        if (jack_port_by_name(client, source.c_str()) == nullptr) return;
        jack_connect(client, source.c_str(), jack_port_name(input));
    }
};

JackTap::JackTap(Options options) : impl_(std::make_unique<Impl>()) {
    impl_->opts = std::move(options);
    impl_->scratch_left.assign(kReadChunk, 0.0f);
    impl_->scratch_right.assign(kReadChunk, 0.0f);
}

JackTap::~JackTap() { impl_->close(); }

bool JackTap::open(std::string& error) {
    Impl& d = *impl_;
    if (d.client != nullptr) return true;
    d.server_gone.store(false, std::memory_order_relaxed);
    jack_status_t status{};
    d.client = jack_client_open(d.opts.client_name.c_str(), JackNoStartServer, &status);
    if (d.client == nullptr) {
        error = "no JACK or PipeWire server answered";
        return false;
    }
    d.rate = jack_get_sample_rate(d.client);
    const std::size_t frames = static_cast<std::size_t>(d.opts.ring_seconds * d.rate) + 1;
    d.left = std::make_unique<RingBuffer<float>>(frames);
    d.right = std::make_unique<RingBuffer<float>>(frames);
    d.in_left = jack_port_register(d.client, "in_l", JACK_DEFAULT_AUDIO_TYPE, JackPortIsInput, 0);
    d.in_right = jack_port_register(d.client, "in_r", JACK_DEFAULT_AUDIO_TYPE, JackPortIsInput, 0);
    if (d.in_left == nullptr || d.in_right == nullptr) {
        error = "cannot register the listening ports";
        d.close();
        return false;
    }
    jack_set_process_callback(d.client, &Impl::process_cb, &d);
    jack_on_shutdown(d.client, &Impl::shutdown_cb, &d);
    if (jack_activate(d.client) != 0) {
        error = "cannot activate the listening client";
        d.close();
        return false;
    }
    return true;
}

bool JackTap::is_open() const { return impl_->client != nullptr; }

void JackTap::maintain() {
    Impl& d = *impl_;
    if (d.client == nullptr) return;
    if (d.server_gone.load(std::memory_order_acquire)) {
        // The server closed us; jack_client_close is still ours to call.
        jack_client_close(d.client);
        d.client = nullptr;
        d.in_left = d.in_right = nullptr;
        return;
    }
    d.join(d.in_left, d.opts.source_left);
    d.join(d.in_right, d.opts.source_right);
}

bool JackTap::joined() const {
    const Impl& d = *impl_;
    return d.client != nullptr && !d.server_gone.load(std::memory_order_acquire) &&
           jack_port_connected(d.in_left) > 0 && jack_port_connected(d.in_right) > 0;
}

uint32_t JackTap::sample_rate() const { return impl_->client != nullptr ? impl_->rate : 0; }

std::size_t JackTap::read(float* interleaved, std::size_t frames) {
    Impl& d = *impl_;
    if (!d.left || !d.right) return 0;
    std::size_t n = std::min({frames, kReadChunk, d.left->read_space(), d.right->read_space()});
    n = d.left->read(d.scratch_left.data(), n);
    n = d.right->read(d.scratch_right.data(), n);
    for (std::size_t i = 0; i < n; ++i) {
        interleaved[2 * i] = d.scratch_left[i];
        interleaved[2 * i + 1] = d.scratch_right[i];
    }
    return n;
}

uint64_t JackTap::dropped_blocks() const { return impl_->dropped.load(std::memory_order_relaxed); }

}  // namespace sonora

// SPDX-License-Identifier: GPL-3.0-or-later
#include "socket_engine_link.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include "sonora/command.h"
#include "sonora/platform/ipc.h"

namespace sonora::agent::bridge {
namespace {

using Clock = std::chrono::steady_clock;

int remaining_ms(Clock::time_point end) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now());
    return static_cast<int>(std::max<std::chrono::milliseconds::rep>(0, left.count()));
}

}  // namespace

SocketEngineLink::SocketEngineLink(Options options) : opts_(std::move(options)) {
    if (opts_.endpoint.empty()) opts_.endpoint = platform::default_control_endpoint();
}

SocketEngineLink::~SocketEngineLink() {
    if (channel_) channel_->shutdown();
}

void SocketEngineLink::drop(const std::string& why) {
    if (channel_) channel_->shutdown();
    channel_.reset();
    greeted_ = false;
    capabilities_.clear();
    reassembler_ = api::wire::Reassembler();
    last_error_ = why;
}

SocketEngineLink::Got SocketEngineLink::next_message(int timeout_ms, std::string& message) {
    const Clock::time_point end = Clock::now() + std::chrono::milliseconds(timeout_ms);
    std::string frame, error;
    for (;;) {
        // The Hello's first frame carries the state block; the server reads
        // no meters, so the region is taken and closed.
        std::unique_ptr<platform::SharedRegion> region;
        const platform::IoStatus s =
            channel_->receive(frame, api::wire::kMaxFrameBytes, &region, remaining_ms(end), error);
        if (s == platform::IoStatus::WouldBlock) return Got::Timeout;
        if (s != platform::IoStatus::Ok) {
            drop(s == platform::IoStatus::Closed ? "the engine closed the connection" : error);
            return Got::Lost;
        }
        switch (reassembler_.add(frame, message, error)) {
            case api::wire::Reassembler::Result::Partial: break;
            case api::wire::Reassembler::Result::Complete: return Got::Message;
            case api::wire::Reassembler::Result::Error:
                drop("the engine framed a message wrongly: " + error);
                return Got::Lost;
        }
        if (remaining_ms(end) == 0) return Got::Timeout;
    }
}

bool SocketEngineLink::greet() {
    std::string message, error;
    const Got got = next_message(opts_.hello_timeout_ms, message);
    if (got != Got::Message) {
        if (got == Got::Timeout) drop("the engine did not say hello in time");
        return false;
    }
    uint32_t protocol = 0, layout = 0;
    if (!api::wire::decode_hello_versions(message, protocol, layout, error)) {
        drop("the engine did not say hello: " + error);
        return false;
    }
    error = api::wire::version_mismatch(protocol, layout);
    if (!error.empty()) {
        drop(error);
        return false;
    }
    api::Hello hello;
    if (!api::wire::decode(message, hello, error)) {
        drop("the engine's hello does not parse: " + error);
        return false;
    }
    capabilities_ = std::move(hello.capabilities);
    greeted_ = true;
    last_error_.clear();
    return true;
}

bool SocketEngineLink::ensure_connected() {
    if (greeted_) return true;
    std::string error;
    channel_ = platform::ControlChannel::connect(opts_.endpoint, error);
    if (!channel_) {
        last_error_ = "no engine answered: " + error;
        return false;
    }
    reassembler_ = api::wire::Reassembler();
    return greet();
}

bool SocketEngineLink::has_capability(std::string_view name) const {
    return std::find(capabilities_.begin(), capabilities_.end(), name) != capabilities_.end();
}

EngineLink::Reply SocketEngineLink::request(const char* command, const std::string& argument,
                                            std::string& text) {
    if (!ensure_connected()) {
        text = last_error_;
        return Reply::Lost;
    }
    api::CommandRequest r = api::agent_request(command, argument);
    r.seq = next_seq_++;
    std::string bytes, error;
    api::wire::encode(r, bytes);
    std::vector<std::string> frames;
    if (!api::wire::split_frames(bytes, frames, error)) {
        text = error;
        return Reply::Refused;
    }
    for (const std::string& f : frames) {
        if (channel_->send(f, opts_.reply_timeout_ms, error) != platform::IoStatus::Ok) {
            drop("the engine stopped reading requests");
            text = last_error_;
            return Reply::Lost;
        }
    }
    const Clock::time_point end = Clock::now() + std::chrono::milliseconds(opts_.reply_timeout_ms);
    std::string message;
    for (;;) {
        const Got got = next_message(remaining_ms(end), message);
        if (got == Got::Timeout) {
            // A late reply would answer the wrong request; start clean.
            drop(std::string("the engine did not answer ") + command + " in time");
        }
        if (got != Got::Message) {
            text = last_error_;
            return Reply::Lost;
        }
        api::wire::Type type{};
        if (!api::wire::peek_type(message, type) || type != api::wire::Type::CommandReply) continue;
        api::CommandReply reply;
        if (!api::wire::decode(message, reply, error)) {
            // Skipped, it would look like an engine that never answered.
            drop(std::string("the engine's reply to ") + command + " does not parse: " + error);
            text = last_error_;
            return Reply::Lost;
        }
        if (reply.seq != r.seq) continue;
        text = std::move(reply.message);
        return reply.result == DispatchResult::Ok ? Reply::Ok : Reply::Refused;
    }
}

}  // namespace sonora::agent::bridge

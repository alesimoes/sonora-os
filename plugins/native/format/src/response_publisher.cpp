// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/format/response_publisher.h"

#include <cmath>
#include <cstring>

#include "sonora/native/response_curves.h"
#include "sonora/native/telemetry.h"

namespace sonora::native::format {

ResponsePublisher::ResponsePublisher(Bridge& bridge)
    : bridge_(bridge),
      count_(bridge.descriptor().param_count),
      now_(new float[count_ == 0 ? 1 : count_]()),
      last_(new float[count_ == 0 ? 1 : count_]()),
      writer_(new Telemetry(Telemetry::Deferred{})) {}

ResponsePublisher::~ResponsePublisher() = default;

void ResponsePublisher::set_block(void* block) noexcept {
    block_ = block;
    writer_->bind(static_cast<plugin::TelemetryBlock*>(block));
    published_ = false;
}

void ResponsePublisher::set_sample_rate(double rate) noexcept {
    if (rate > 0.0 && rate != sample_rate_) {
        sample_rate_ = rate;
        published_ = false;  // the frequency curves move with the rate
    }
}

bool ResponsePublisher::active() const noexcept {
    return block_ != nullptr && bridge_.processor().response() != nullptr;
}

int32_t ResponsePublisher::publish(std::int32_t band) noexcept {
    const ResponseModel* model = bridge_.processor().response();
    if (model == nullptr || block_ == nullptr) return plugin::kResponseNone;
    for (std::uint32_t i = 0; i < count_; ++i) now_[i] = bridge_.value(i);
    // Bitwise, so a value that went NaN and back still counts as a change.
    const float loaded = host_tempo_.load(std::memory_order_relaxed);
    const float tempo = model->follows_host_tempo() ? loaded : 0.0f;
    const bool same = published_ && band == last_band_ && std::memcmp(&tempo, &last_tempo_, sizeof tempo) == 0 &&
                      std::memcmp(now_.get(), last_.get(), sizeof(float) * count_) == 0;
    if (same) return plugin::kResponseUnchanged;
    const ParamSnapshot snap{now_.get(), count_, std::isfinite(tempo) && tempo > 0.0f ? double(tempo) : 0.0};
    if (!publish_response(*model, snap, sample_rate_, band, *writer_)) return plugin::kResponseNone;
    std::memcpy(last_.get(), now_.get(), sizeof(float) * count_);
    last_band_ = band;
    last_tempo_ = tempo;
    published_ = true;
    return plugin::kResponsePublished;
}

int32_t ResponsePublisher::hook(void* context, std::int32_t band) noexcept {
    return context != nullptr ? static_cast<ResponsePublisher*>(context)->publish(band) : plugin::kResponseNone;
}

}  // namespace sonora::native::format

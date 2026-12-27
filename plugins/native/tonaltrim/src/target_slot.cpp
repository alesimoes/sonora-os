// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/target_slot.h"

#include <fstream>

#include "sonora/tonaltrim/target.h"

namespace sonora::tonaltrim {

namespace {

// The size is checked before anything is read, and at most cap + 1 bytes are
// ever taken, so a recording or a multi-GB file picked by mistake costs
// neither time nor memory on the control thread.
bool read_text(const std::string& path, std::string& text, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = "cannot open the target file";
        return false;
    }
    constexpr std::size_t kCap = TargetSlot::kMaxFileBytes;
    f.seekg(0, std::ios::end);
    const std::streamoff size = f.tellg();
    f.seekg(0, std::ios::beg);
    if (size > static_cast<std::streamoff>(kCap)) {
        error = "the target file is too large to be a shape";
        return false;
    }
    text.assign(kCap + 1, '\0');
    f.read(&text[0], static_cast<std::streamsize>(kCap + 1));
    text.resize(static_cast<std::size_t>(f.gcount()));
    if (text.size() > kCap) {
        error = "the target file is too large to be a shape";
        return false;
    }
    return true;
}

}  // namespace

bool TargetSlot::load(const std::string& path, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    TargetShape shape = neutral_target();
    if (!path.empty()) {
        std::string text;
        if (!read_text(path, text, error)) return false;
        std::string why;
        // A plain target first; then the two analysis reports a reference is
        // usually kept as (the tone pass's reference spectrum, the Master
        // Assistant's report). Before this only the plain target was tried
        // and a reference profile was refused. The plain reader's reason is
        // the one reported: it names the format to write.
        std::string other;
        if (!parse_target_json(text, shape, why) && !target_from_reference_spectrum(text, shape, other) &&
            !target_from_master_report(text, shape, other)) {
            error = "not a usable target shape: " + why;
            return false;
        }
    }
    publish(shape.db);
    path_ = path;
    return true;
}

bool TargetSlot::load_spectrum(const std::string& path, const std::vector<double>& hz,
                               const std::vector<double>& db, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    TargetShape shape = neutral_target();
    if (!target_from_spectrum(hz, db, {}, shape, error)) return false;
    publish(shape.db);
    path_ = path;
    return true;
}

std::string TargetSlot::path() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return path_;
}

// Writer: the counter is odd while the values change, so a reader that sees
// an odd or a moved counter discards what it copied.
void TargetSlot::publish(const std::array<double, kBands>& shape) noexcept {
    const std::uint32_t s = seq_.load(std::memory_order_relaxed);
    seq_.store(s + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    for (std::size_t i = 0; i < kBands; ++i) values_[i].store(shape[i], std::memory_order_relaxed);
    seq_.store(s + 2, std::memory_order_release);
}

bool TargetSlot::read(std::array<double, kBands>& out) const noexcept {
    const std::uint32_t s1 = seq_.load(std::memory_order_acquire);
    if ((s1 & 1u) != 0u) return false;
    std::array<double, kBands> tmp;
    for (std::size_t i = 0; i < kBands; ++i) tmp[i] = values_[i].load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (seq_.load(std::memory_order_relaxed) != s1) return false;
    out = tmp;
    return true;
}

}  // namespace sonora::tonaltrim

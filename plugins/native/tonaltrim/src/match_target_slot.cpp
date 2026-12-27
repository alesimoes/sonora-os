// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tonaltrim/match_target_slot.h"

#include <fstream>
#include <utility>

#include "sonora/tonaltrim/match_target.h"

namespace sonora::tonaltrim {

namespace {

// The size is checked before anything is read, and at most cap + 1 bytes are
// ever taken.
bool read_text(const std::string& path, std::string& text, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = "cannot open the target file";
        return false;
    }
    constexpr std::size_t kCap = MatchTargetSlot::kMaxFileBytes;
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

void MatchTargetSlot::set_grid(const std::vector<double>& grid_hz, const MatchGridSpec& spec) {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool same = grid_hz == grid_hz_;
    grid_hz_ = grid_hz;
    spec_ = spec;
    if (same || points_.hz.empty()) return;
    // Points one grid took are taken by any: only their shape was checked.
    MatchTarget t;
    std::string error;
    if (resample(points_, t, error)) publish(&t);
}

bool MatchTargetSlot::resample(const MatchPoints& points, MatchTarget& out, std::string& error) const {
    if (grid_hz_.empty() || grid_hz_.size() > kMatchMaxGridPoints) {
        error = "the match grid is not set";
        return false;
    }
    if (!match_target_from_points(points.hz, points.db, points.weight, grid_hz_, out, error)) return false;
    smooth_match_target(spec_, grid_hz_, out);
    return true;
}

bool MatchTargetSlot::load(const std::string& path, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (path.empty()) {
        publish(nullptr);
        path_.clear();
        points_ = {};
        return true;
    }
    std::string text;
    if (!read_text(path, text, error)) return false;
    MatchPoints points;
    MatchTarget t;
    std::string why;
    std::string other;
    if (!(read_match_target_json(text, points, why) && resample(points, t, why)) &&
        !(read_match_reference_json(text, points, other) && resample(points, t, other))) {
        error = "not a usable target shape: " + why;
        return false;
    }
    publish(&t);
    points_ = std::move(points);
    path_ = path;
    return true;
}

bool MatchTargetSlot::load_points(const std::string& path, const std::vector<double>& hz,
                                  const std::vector<double>& db, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    MatchPoints points{hz, db, {}};
    MatchTarget t;
    if (!resample(points, t, error)) return false;
    publish(&t);
    points_ = std::move(points);
    path_ = path;
    return true;
}

std::string MatchTargetSlot::path() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return path_;
}

// Writer: the counter is odd while the values change, so a reader that sees
// an odd or a moved counter discards what it copied.
void MatchTargetSlot::publish(const MatchTarget* target) noexcept {
    const std::uint32_t s = seq_.load(std::memory_order_relaxed);
    seq_.store(s + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    if (target != nullptr) {
        for (std::size_t i = 0; i < target->db.size(); ++i) {
            db_[i].store(target->db[i], std::memory_order_relaxed);
            weight_[i].store(target->weight[i], std::memory_order_relaxed);
        }
        cover_first_.store(target->cover_first, std::memory_order_relaxed);
        cover_last_.store(target->cover_last, std::memory_order_relaxed);
        cover_low_hz_.store(target->cover_low_hz, std::memory_order_relaxed);
        cover_high_hz_.store(target->cover_high_hz, std::memory_order_relaxed);
    }
    present_.store(target != nullptr, std::memory_order_relaxed);
    seq_.store(s + 2, std::memory_order_release);
}

bool MatchTargetSlot::read(double* db, double* weight, std::uint32_t count, bool& present,
                           MatchTargetCover* cover) const noexcept SONORA_RT {
    const std::uint32_t s1 = seq_.load(std::memory_order_acquire);
    if ((s1 & 1u) != 0u || count > kMatchMaxGridPoints) return false;
    const bool p = present_.load(std::memory_order_relaxed);
    if (p) {
        for (std::uint32_t i = 0; i < count; ++i) {
            db[i] = db_[i].load(std::memory_order_relaxed);
            weight[i] = weight_[i].load(std::memory_order_relaxed);
        }
    }
    MatchTargetCover c;
    if (p) {
        c = {cover_first_.load(std::memory_order_relaxed), cover_last_.load(std::memory_order_relaxed),
             cover_low_hz_.load(std::memory_order_relaxed), cover_high_hz_.load(std::memory_order_relaxed)};
    }
    std::atomic_thread_fence(std::memory_order_acquire);
    if (seq_.load(std::memory_order_relaxed) != s1) return false;
    present = p;
    if (cover != nullptr) *cover = c;
    return true;
}

}  // namespace sonora::tonaltrim

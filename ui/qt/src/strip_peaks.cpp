// SPDX-License-Identifier: GPL-3.0-or-later
#include "strip_peaks.h"

#include <algorithm>
#include <cmath>

#include "meter_model.h"

namespace sonora::ui {

namespace {
// The state block's own mark for a blown-up plug-in is 16 (+24 dBFS); an
// infinity from anywhere else is shown as no more than that.
constexpr float kMostPeak = 16.0f;
// Below this the number would say less than "-inf" does.
constexpr float kLeastPeak = 1e-6f;   // -120 dBFS
}  // namespace

void StripPeaks::resize(std::size_t tracks, std::size_t buses) {
    on_ = true;
    if (tracks == tracks_.size() && buses == buses_.size()) return;
    tracks_.resize(tracks, 0.0f);
    buses_.resize(buses, 0.0f);
    announce();
}

void StripPeaks::raise(float& held, float peak) {
    // False for a NaN, which carries no level.
    if (!(peak > held)) return;
    held = std::min(peak, kMostPeak);
    dirty_ = true;
}

void StripPeaks::take(MeterFeed& feed, EngineAdapter& engine, MeterPoint point) {
    if (!on_) return;
    float peak = 0.0f;
    for (std::size_t ch = 0; ch < tracks_.size(); ++ch) {
        const bool read = point == MeterPoint::Pre ? feed.input(engine, ch, peak)
                                                   : feed.post_max(engine, ch, peak);
        if (read) raise(tracks_[ch], peak);
    }
    for (std::size_t side = 0; side < 2; ++side) {
        for (std::size_t b = 0; b < buses_.size(); ++b) {
            if (feed.aux(engine, b, side, peak)) raise(buses_[b], peak);
        }
        if (feed.bus(engine, side, peak)) raise(master_, peak);
    }
    if (++quiet_ticks_ >= kTicksPerSignal && dirty_) announce();
}

void StripPeaks::announce() {
    dirty_ = false;
    quiet_ticks_ = 0;
    ++revision_;
    emit changed();
}

const float* StripPeaks::at(int kind, int index) const {
    if (kind == Master) return &master_;
    const std::vector<float>& v = kind == Aux ? buses_ : tracks_;
    return index >= 0 && static_cast<std::size_t>(index) < v.size()
               ? &v[static_cast<std::size_t>(index)]
               : nullptr;
}

QString StripPeaks::text(int kind, int index) const {
    const float* p = at(kind, index);
    if (p == nullptr || *p < kLeastPeak) return QStringLiteral("-inf");
    const double db = 20.0 * std::log10(static_cast<double>(*p));
    const QString number = QString::number(db, 'f', 1);
    return db >= 0.05 ? QLatin1Char('+') + number : number;
}

bool StripPeaks::over(int kind, int index) const {
    const float* p = at(kind, index);
    return p != nullptr && *p >= kOverPeak;
}

void StripPeaks::clear(int kind, int index) {
    if (kind == Master) {
        master_ = 0.0f;
    } else {
        std::vector<float>& v = kind == Aux ? buses_ : tracks_;
        if (index < 0 || static_cast<std::size_t>(index) >= v.size()) return;
        v[static_cast<std::size_t>(index)] = 0.0f;
    }
    announce();
}

void StripPeaks::clearAll() {
    std::fill(buses_.begin(), buses_.end(), 0.0f);
    master_ = 0.0f;
    clearTracks();
}

void StripPeaks::clearTracks() {
    std::fill(tracks_.begin(), tracks_.end(), 0.0f);
    announce();
}

}  // namespace sonora::ui

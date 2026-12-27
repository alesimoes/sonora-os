// SPDX-License-Identifier: GPL-3.0-or-later
//
// The highest level each mixer strip has reached since it was last cleared,
// in numbers: what a console's peak readout holds. The meter's bar falls and
// its marker lets go after two seconds; this stays until the operator clears
// it (a click on the number; Alt-click clears every strip).
//
// Read every tick for every strip, whether its window is shown or not: the
// peak rings hold a short past, and a maximum with a hole in it would lie.
// The reads go through the shell's MeterFeed, so a strip whose meter is drawn
// costs no second read. Nothing is read until resize() names some strips.
#pragma once

#include <QObject>
#include <QString>
#include <cstddef>
#include <vector>

#include "meter_feed.h"

namespace sonora::ui {

class StripPeaks : public QObject {
    Q_OBJECT
    // Moves whenever a number shown changes; a readout binds to it.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    enum Kind { Track = 0, Aux = 1, Master = 2 };
    Q_ENUM(Kind)

    explicit StripPeaks(QObject* parent = nullptr) : QObject(parent) {}

    // The document's strips; a strip already there keeps its maximum.
    void resize(std::size_t tracks, std::size_t buses);
    // One tick's peaks. Tracks are read where their meters are (`point`).
    void take(MeterFeed& feed, EngineAdapter& engine, MeterPoint point);

    int revision() const { return revision_; }
    // "-6.0", "+1.2", or "-inf" while nothing has been heard.
    Q_INVOKABLE QString text(int kind, int index) const;
    // At or past full scale since the clear.
    Q_INVOKABLE bool over(int kind, int index) const;
    Q_INVOKABLE void clear(int kind, int index);
    Q_INVOKABLE void clearAll();
    // The tracks' point moved: what was read at the other says nothing here.
    void clearTracks();

signals:
    void changed();

private:
    const float* at(int kind, int index) const;
    void raise(float& held, float peak);
    void announce();

    // Signals at most every this many ticks: eighteen strips rising at once
    // must not re-evaluate every readout sixty times a second.
    static constexpr int kTicksPerSignal = 6;

    std::vector<float> tracks_;   // linear
    std::vector<float> buses_;
    float master_ = 0.0f;
    bool on_ = false;
    bool dirty_ = false;
    int quiet_ticks_ = 0;
    int revision_ = 0;
};

}  // namespace sonora::ui

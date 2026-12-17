// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Bass Mono's curve window (docs/plugins/as-bass-mono.md): side width in
// percent against log frequency, 20 Hz - 20 kHz, with the transition band
// shaded and the crossover marked. It draws bass_mono_curve.h's analytic
// response from the four positions it is given and nothing else: no audio,
// no engine traffic. While bypassed it draws a flat 100 % in the dim colour
// (what the processor then does), never the curve of settings it ignores.
#pragma once

#include <QColor>
#include <QPointF>
#include <QQuickPaintedItem>

namespace sonora::ui {

class BassMonoCurveItem : public QQuickPaintedItem {
    Q_OBJECT
    // Normalised positions (0..1) of Mono Below, Width Low and Width High, and Slope's step (0..3).
    Q_PROPERTY(double freqPosition READ freqPosition WRITE setFreqPosition NOTIFY changed)
    Q_PROPERTY(int slopeStep READ slopeStep WRITE setSlopeStep NOTIFY changed)
    Q_PROPERTY(double lowPosition READ lowPosition WRITE setLowPosition NOTIFY changed)
    Q_PROPERTY(double highPosition READ highPosition WRITE setHighPosition NOTIFY changed)
    Q_PROPERTY(bool bypassed READ bypassed WRITE setBypassed NOTIFY changed)
    Q_PROPERTY(QColor ink READ ink WRITE setInk NOTIFY changed)
    Q_PROPERTY(QColor lineColor READ lineColor WRITE setLineColor NOTIFY changed)
    // What the pointer reads at its place on the plot ("1.2 kHz  100 %"); empty off the plot.
    Q_PROPERTY(QString hoverText READ hoverText NOTIFY hoverChanged)

public:
    explicit BassMonoCurveItem(QQuickItem* parent = nullptr);

    double freqPosition() const { return freq_; }
    int slopeStep() const { return slope_; }
    double lowPosition() const { return low_; }
    double highPosition() const { return high_; }
    bool bypassed() const { return bypassed_; }
    QColor ink() const { return ink_; }
    QColor lineColor() const { return line_; }
    QString hoverText() const { return hover_text_; }
    void setFreqPosition(double v);
    void setSlopeStep(int v);
    void setLowPosition(double v);
    void setHighPosition(double v);
    void setBypassed(bool v);
    void setInk(const QColor& c);
    void setLineColor(const QColor& c);

    void paint(QPainter* p) override;

signals:
    void changed();
    void hoverChanged();

protected:
    void hoverMoveEvent(QHoverEvent* e) override;
    void hoverLeaveEvent(QHoverEvent* e) override;

private:
    QRectF plot() const;
    void touch();

    double freq_ = 0.5;
    int slope_ = 1;
    double low_ = 0.0;
    double high_ = 0.5;
    bool bypassed_ = false;
    QColor ink_{0xef, 0xe4, 0xc2};
    QColor line_{0xff, 0xb0, 0x2e};
    QString hover_text_;
};

}  // namespace sonora::ui

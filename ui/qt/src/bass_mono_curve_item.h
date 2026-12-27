// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Bass Mono's curve window (docs/plugins/as-bass-mono.md): the level of
// the sides in dB against log frequency, 20 Hz - 2 kHz where the fold is, with
// MONO BELOW and the point 6 dB down marked, and as a thin line how far the
// sides lead the centre (0 at the bottom, 180 degrees at the top). It draws bass_mono_curve.h's analytic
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
    // Normalised positions (0..1) of Mono Below, Width Low and Width High, and Slope's step (0..4).
    Q_PROPERTY(double freqPosition READ freqPosition WRITE setFreqPosition NOTIFY changed)
    Q_PROPERTY(int slopeStep READ slopeStep WRITE setSlopeStep NOTIFY changed)
    Q_PROPERTY(double lowPosition READ lowPosition WRITE setLowPosition NOTIFY changed)
    Q_PROPERTY(double highPosition READ highPosition WRITE setHighPosition NOTIFY changed)
    Q_PROPERTY(bool cleanOnDial READ cleanOnDial WRITE setCleanOnDial NOTIFY changed)
    // "sides 6 dB down at 90.0 Hz"; what the pointer needs no hover for.
    Q_PROPERTY(QString foldText READ foldText NOTIFY changed)
    Q_PROPERTY(bool bypassed READ bypassed WRITE setBypassed NOTIFY changed)
    Q_PROPERTY(QColor ink READ ink WRITE setInk NOTIFY changed)
    Q_PROPERTY(QColor lineColor READ lineColor WRITE setLineColor NOTIFY changed)
    // What the pointer reads at its place on the plot ("120 Hz  -4.1 dB  62 %  +58°"); empty off the plot.
    Q_PROPERTY(QString hoverText READ hoverText NOTIFY hoverChanged)

public:
    explicit BassMonoCurveItem(QQuickItem* parent = nullptr);

    double freqPosition() const { return freq_; }
    int slopeStep() const { return slope_; }
    double lowPosition() const { return low_; }
    double highPosition() const { return high_; }
    bool cleanOnDial() const { return clean_on_dial_; }
    QString foldText() const;
    bool bypassed() const { return bypassed_; }
    QColor ink() const { return ink_; }
    QColor lineColor() const { return line_; }
    QString hoverText() const { return hover_text_; }
    void setFreqPosition(double v);
    void setSlopeStep(int v);
    void setLowPosition(double v);
    void setHighPosition(double v);
    void setCleanOnDial(bool v);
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
    bool clean_on_dial_ = false;
    bool bypassed_ = false;
    QColor ink_{0xef, 0xe4, 0xc2};
    QColor line_{0xff, 0xb0, 0x2e};
    QString hover_text_;
};

}  // namespace sonora::ui

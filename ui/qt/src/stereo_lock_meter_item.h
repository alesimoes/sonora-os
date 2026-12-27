// SPDX-License-Identifier: GPL-3.0-or-later
//
// One band's meter pair on AS Stereo Lock's faceplate (docs/plugins/as-stereo-lock.md,
// "Meters"): the L-R balance bar (+-6 dB, positive = right louder) and the
// correlation bar (-1..+1) with the band's target as a triangle, each with an
// "in" cursor and an "out" tick, then the width (side over mid, -30..+6 dB)
// and, while the band compresses, how far the mid and the side are turned
// down (0-12 dB). It draws what the processor publishes and nothing else; a value that is not a finite number is "no
// reading" (cursors hidden, readout "--"), never a zero. The cursors are
// smoothed here, at the interface's rate (advance()), never in the processor.
#pragma once

#include <QColor>
#include <QQuickPaintedItem>
#include <QString>

namespace sonora::ui {

class StereoLockMeterItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(double balanceIn READ balanceIn WRITE setBalanceIn NOTIFY changed)
    Q_PROPERTY(double balanceOut READ balanceOut WRITE setBalanceOut NOTIFY changed)
    Q_PROPERTY(double corrIn READ corrIn WRITE setCorrIn NOTIFY changed)
    Q_PROPERTY(double corrOut READ corrOut WRITE setCorrOut NOTIFY changed)
    Q_PROPERTY(double widthIn READ widthIn WRITE setWidthIn NOTIFY changed)
    Q_PROPERTY(double widthOut READ widthOut WRITE setWidthOut NOTIFY changed)
    Q_PROPERTY(double reductionMid READ reductionMid WRITE setReductionMid NOTIFY changed)
    Q_PROPERTY(double reductionSide READ reductionSide WRITE setReductionSide NOTIFY changed)
    // The band's TARGET, 0..0.95, live with its knob.
    Q_PROPERTY(double target READ target WRITE setTarget NOTIFY changed)
    // Bypass: the cursors dim and no "out" is drawn (the processor reports what it measures at its input).
    Q_PROPERTY(bool bypassed READ bypassed WRITE setBypassed NOTIFY changed)
    // Whether the processor works on that stage of the band: a stage it skips has no "out".
    Q_PROPERTY(bool balanceActive READ balanceActive WRITE setBalanceActive NOTIFY changed)
    Q_PROPERTY(bool corrActive READ corrActive WRITE setCorrActive NOTIFY changed)
    Q_PROPERTY(bool compActive READ compActive WRITE setCompActive NOTIFY changed)
    Q_PROPERTY(QColor ink READ ink WRITE setInk NOTIFY changed)
    Q_PROPERTY(QString balanceText READ balanceText NOTIFY changed)
    Q_PROPERTY(QString corrText READ corrText NOTIFY changed)
    Q_PROPERTY(QString widthText READ widthText NOTIFY changed)
    Q_PROPERTY(QString reductionText READ reductionText NOTIFY changed)
    // What is on the screen now (smoothed); NaN: not drawn.
    Q_PROPERTY(double shownBalanceIn READ shownBalanceIn NOTIFY changed)
    Q_PROPERTY(double shownCorrIn READ shownCorrIn NOTIFY changed)

public:
    explicit StereoLockMeterItem(QQuickItem* parent = nullptr);

    double balanceIn() const { return bal_in_; }
    double balanceOut() const { return bal_out_; }
    double corrIn() const { return corr_in_; }
    double corrOut() const { return corr_out_; }
    double widthIn() const { return width_in_; }
    double widthOut() const { return width_out_; }
    double reductionMid() const { return red_mid_; }
    double reductionSide() const { return red_side_; }
    bool compActive() const { return comp_active_; }
    QString widthText() const;
    QString reductionText() const;
    double target() const { return target_; }
    bool bypassed() const { return bypassed_; }
    bool balanceActive() const { return bal_active_; }
    bool corrActive() const { return corr_active_; }
    QColor ink() const { return ink_; }
    QString balanceText() const;
    QString corrText() const;
    double shownBalanceIn() const { return shown_bal_in_; }
    double shownCorrIn() const { return shown_corr_in_; }
    void setBalanceIn(double v);
    void setBalanceOut(double v);
    void setCorrIn(double v);
    void setCorrOut(double v);
    void setWidthIn(double v);
    void setWidthOut(double v);
    void setReductionMid(double v);
    void setReductionSide(double v);
    void setCompActive(bool v);
    void setTarget(double v);
    void setBypassed(bool v);
    void setBalanceActive(bool v);
    void setCorrActive(bool v);
    void setInk(const QColor& c);

    // Moves the shown values toward the readings by `ms` of display time; the
    // faceplate's timer calls it (at most 30 times a second), a test calls it with a number.
    Q_INVOKABLE void advance(double ms);

    void paint(QPainter* p) override;

signals:
    void changed();

private:
    bool balance_out_shown() const;
    bool corr_out_shown() const;
    bool width_out_shown() const;
    void paint_width(QPainter* p) const;
    void paint_reduction(QPainter* p) const;
    void touch();

    double bal_in_, bal_out_, corr_in_, corr_out_;  // NaN until the first frame
    double shown_bal_in_, shown_bal_out_, shown_corr_in_, shown_corr_out_;
    double width_in_, width_out_, red_mid_, red_side_;
    double shown_width_in_, shown_width_out_, shown_red_mid_, shown_red_side_;
    double target_ = 0.5;
    bool bypassed_ = false;
    bool bal_active_ = true;
    bool corr_active_ = true;
    bool comp_active_ = false;
    QColor ink_{0xef, 0xe6, 0xc8};
};

}  // namespace sonora::ui

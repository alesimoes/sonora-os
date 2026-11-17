// SPDX-License-Identifier: GPL-3.0-or-later
//
// A toolbar icon: an SVG from ui/qt/icons painted in one colour (ADR-0250).
// The SVGs use currentColor, which Qt draws black, and a shader tint cannot
// lift black, so the colour is written into the SVG text before it is
// rasterised, at the window's device pixel ratio. Painted with QPainter, so
// it draws the same on the OpenGL and the software scene graph and needs no
// engine-side registration.
#pragma once

#include <QColor>
#include <QImage>
#include <QQuickPaintedItem>
#include <QString>

namespace sonora::ui {

// The icon rasterised at `pixels` square in `colour`; null if the file is
// missing or the SVG plugin cannot read it. Cached by name, colour and size.
QImage render_icon(const QString& name, const QColor& colour, int pixels);

class IconItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY changed)
    // True once the SVG was found and rasterised; a missing icon is not a
    // silently empty button.
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)

public:
    explicit IconItem(QQuickItem* parent = nullptr);

    QString name() const { return name_; }
    void setName(const QString& n);
    QColor color() const { return color_; }
    void setColor(const QColor& c);
    bool loaded() const { return loaded_; }

    void paint(QPainter* painter) override;

signals:
    void changed();

private:
    QString name_;
    QColor color_{Qt::white};
    bool loaded_ = false;
};

}  // namespace sonora::ui

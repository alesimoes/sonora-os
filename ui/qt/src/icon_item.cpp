// SPDX-License-Identifier: GPL-3.0-or-later
#include "icon_item.h"

#include <QBuffer>
#include <QFile>
#include <QHash>
#include <QImageReader>
#include <QPainter>
#include <QQuickWindow>

namespace sonora::ui {

QImage render_icon(const QString& name, const QColor& colour, int pixels) {
    static QHash<QString, QImage> cache;
    if (name.isEmpty() || pixels <= 0) return {};
    const QString key = name + QLatin1Char('|') + colour.name(QColor::HexArgb) + QLatin1Char('|') +
                        QString::number(pixels);
    if (const auto it = cache.constFind(key); it != cache.constEnd()) return it.value();
    QFile file(QStringLiteral(":/sonora/icons/") + name + QStringLiteral(".svg"));
    if (!file.open(QIODevice::ReadOnly)) return {};
    QByteArray svg = file.readAll();
    svg.replace("currentColor", colour.name(QColor::HexRgb).toLatin1());
    QBuffer buffer(&svg);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "svg");
    reader.setScaledSize(QSize(pixels, pixels));
    QImage image = reader.read();
    if (image.isNull()) return {};
    image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    // The SVG carries the colour but not its alpha (a dimmed icon).
    if (colour.alpha() < 255) {
        QPainter p(&image);
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        p.fillRect(image.rect(), QColor(0, 0, 0, colour.alpha()));
    }
    cache.insert(key, image);
    return image;
}

IconItem::IconItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
}

void IconItem::setName(const QString& n) {
    if (n == name_) return;
    name_ = n;
    update();
    emit changed();
}

void IconItem::setColor(const QColor& c) {
    if (c == color_) return;
    color_ = c;
    update();
    emit changed();
}

void IconItem::paint(QPainter* painter) {
    const qreal dpr = window() != nullptr ? window()->effectiveDevicePixelRatio() : 1.0;
    const int pixels = qRound(qMax(width(), height()) * dpr);
    const QImage image = render_icon(name_, color_, pixels);
    loaded_ = !image.isNull();
    if (!loaded_) return;
    painter->drawImage(QRectF(0, 0, width(), height()), image);
}

}  // namespace sonora::ui

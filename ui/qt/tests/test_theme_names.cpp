// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every `Theme.<name>` the QML reads is something Theme has. A name it does
// not have reads as undefined, and a margin or size built from it is NaN: an
// anchor with such a margin is dropped and the item lands at 0,0 (the Finisher
// tips pill sat over the toolbar for that reason: `Theme.space * 2`).
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QGuiApplication>
#include <QMetaMethod>
#include <QMetaObject>
#include <QMetaProperty>
#include <QRegularExpression>
#include <QSet>
#include <cstdio>

#include "theme_object.h"

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    const QMetaObject& meta = sonora::ui::ThemeObject::staticMetaObject;
    QSet<QString> known;
    for (int i = 0; i < meta.propertyCount(); ++i) known.insert(QString::fromLatin1(meta.property(i).name()));
    for (int i = 0; i < meta.methodCount(); ++i) known.insert(QString::fromLatin1(meta.method(i).name()));

    const QRegularExpression use(QStringLiteral("\\bTheme\\.([A-Za-z_][A-Za-z0-9_]*)"));
    int bad = 0, files = 0;
    QDirIterator it(QStringLiteral(SONORA_QML_DIR), {QStringLiteral("*.qml")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        ++files;
        const QStringList lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
        for (int n = 0; n < lines.size(); ++n) {
            QString code = lines[n];
            const int slashes = code.indexOf(QStringLiteral("//"));
            if (slashes >= 0) code.truncate(slashes);
            auto m = use.globalMatch(code);
            while (m.hasNext()) {
                const QString name = m.next().captured(1);
                if (known.contains(name)) continue;
                std::fprintf(stderr, "FAIL %s:%d: Theme.%s does not exist\n", qPrintable(path), n + 1, qPrintable(name));
                ++bad;
            }
        }
    }
    if (files == 0) { std::fprintf(stderr, "FAIL: no QML files found\n"); return 1; }
    return bad == 0 ? 0 : 1;
}

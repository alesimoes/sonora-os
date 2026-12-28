// SPDX-License-Identifier: GPL-3.0-or-later
#include "cabinet_catalog_map.h"

#include <QString>

#include "sonora/cabinets/catalog.h"

namespace sonora::ui {

namespace {

using namespace sonora::cabinets;

QString magnet_text(Magnet m) {
    switch (m) {
        case Magnet::Ceramic: return QStringLiteral("ceramic");
        case Magnet::Alnico: return QStringLiteral("alnico");
        case Magnet::Unknown: break;
    }
    return QString();
}

QVariantMap cabinet_map(const CabinetInfo& c) {
    QVariantList speakers;
    for (std::uint32_t i = 0; i < c.speaker_count; ++i)
        speakers.append(QVariantMap{{QStringLiteral("x"), c.place[i].x},
                                    {QStringLiteral("y"), c.place[i].y},
                                    {QStringLiteral("radius"), c.place[i].radius}});
    return {{QStringLiteral("choice"), c.choice},
            {QStringLiteral("name"), QString::fromLatin1(c.name)},
            {QStringLiteral("open"), c.back == Back::Open},
            {QStringLiteral("slanted"), c.slanted},
            {QStringLiteral("width"), c.width},
            {QStringLiteral("height"), c.height},
            {QStringLiteral("matched"), c.matched},
            {QStringLiteral("shape"), c.choice >= kFirstShape},
            {QStringLiteral("speakers"), speakers}};
}

QVariantMap build() {
    QVariantList list, speakers, mics, spots, partners;
    for (const CabinetInfo& c : kCabinets) list.append(cabinet_map(c));
    for (const SpeakerInfo& s : kSpeakers)
        speakers.append(QVariantMap{{QStringLiteral("name"), QString::fromLatin1(s.name)},
                                    {QStringLiteral("inches"), s.inches},
                                    {QStringLiteral("watts"), s.watts},
                                    {QStringLiteral("magnet"), magnet_text(s.magnet)},
                                    {QStringLiteral("ohms"), s.ohms},
                                    {QStringLiteral("resonance"), s.resonance_hz},
                                    {QStringLiteral("low"), s.low_hz},
                                    {QStringLiteral("high"), s.high_hz},
                                    {QStringLiteral("sensitivity"), s.sensitivity_db}});
    for (const MicInfo& m : kMics)
        mics.append(QVariantMap{{QStringLiteral("name"), QString::fromLatin1(m.name)},
                                {QStringLiteral("kind"), static_cast<int>(m.kind)},
                                {QStringLiteral("low"), m.low_hz},
                                {QStringLiteral("high"), m.high_hz}});
    for (const MicSpot& s : kSpots)
        spots.append(QVariantMap{{QStringLiteral("name"), QString::fromLatin1(s.name)},
                                 {QStringLiteral("radius"), s.radius}});
    for (const Partner& p : kPartners)
        partners.append(QVariantMap{{QStringLiteral("voice"), p.voice},
                                    {QStringLiteral("cabinet"), p.cabinet},
                                    {QStringLiteral("speaker"), p.speaker},
                                    {QStringLiteral("mic"), p.mic},
                                    {QStringLiteral("sourced"), p.sourced}});
    return {{QStringLiteral("list"), list},     {QStringLiteral("speakers"), speakers},
            {QStringLiteral("mics"), mics},     {QStringLiteral("spots"), spots},
            {QStringLiteral("partners"), partners}, {QStringLiteral("maxDistance"), kMaxDistanceCm}};
}

}  // namespace

QVariantMap cabinet_catalog_map() {
    static const QVariantMap map = build();
    return map;
}

}  // namespace sonora::ui

// SPDX-License-Identifier: GPL-3.0-or-later
//
// theme.h's tokens, for QML, as the `Theme` singleton of the Sonora module.
// QML names a token (Theme.panel, Theme.space2, Theme.textBody); it never
// spells a colour or a size. Every property is CONSTANT: the theme does not
// change while the interface runs, so no binding on it is re-evaluated.
// Written out longhand because moc does not expand macros.
#pragma once

#include <QColor>
#include <QObject>
#include <QString>
#include <QVariantList>

#include "theme.h"

namespace sonora::ui {

class ThemeObject : public QObject {
    Q_OBJECT
    Q_PROPERTY(QColor sunken READ sunken CONSTANT)
    Q_PROPERTY(QColor window READ window CONSTANT)
    Q_PROPERTY(QColor panel READ panel CONSTANT)
    Q_PROPERTY(QColor raised READ raised CONSTANT)
    Q_PROPERTY(QColor hover READ hover CONSTANT)
    Q_PROPERTY(QColor borderSubtle READ borderSubtle CONSTANT)
    Q_PROPERTY(QColor borderStrong READ borderStrong CONSTANT)
    Q_PROPERTY(QColor text READ text CONSTANT)
    Q_PROPERTY(QColor textSecondary READ textSecondary CONSTANT)
    Q_PROPERTY(QColor textTertiary READ textTertiary CONSTANT)
    Q_PROPERTY(QColor textOnAccent READ textOnAccent CONSTANT)
    Q_PROPERTY(QColor accent READ accent CONSTANT)
    Q_PROPERTY(QColor brand READ brand CONSTANT)
    Q_PROPERTY(QColor record READ record CONSTANT)
    Q_PROPERTY(QColor solo READ solo CONSTANT)
    Q_PROPERTY(QColor mute READ mute CONSTANT)
    Q_PROPERTY(QColor marker READ marker CONSTANT)
    Q_PROPERTY(QColor automationVolume READ automationVolume CONSTANT)
    Q_PROPERTY(QColor automationPan READ automationPan CONSTANT)
    Q_PROPERTY(QColor automationTrim READ automationTrim CONSTANT)
    Q_PROPERTY(QColor automationRead READ automationRead CONSTANT)
    Q_PROPERTY(QColor input READ input CONSTANT)
    Q_PROPERTY(QColor caution READ caution CONSTANT)
    Q_PROPERTY(QColor toneWithin READ toneWithin CONSTANT)
    Q_PROPERTY(QColor toneClose READ toneClose CONSTANT)
    Q_PROPERTY(QColor toneBeyond READ toneBeyond CONSTANT)
    Q_PROPERTY(QColor kindAudio READ kindAudio CONSTANT)
    Q_PROPERTY(QColor kindAux READ kindAux CONSTANT)
    Q_PROPERTY(QColor kindBus READ kindBus CONSTANT)
    Q_PROPERTY(QColor kindMaster READ kindMaster CONSTANT)
    Q_PROPERTY(QColor kindMidi READ kindMidi CONSTANT)
    Q_PROPERTY(int kindBadgeSize READ kindBadgeSize CONSTANT)
    Q_PROPERTY(QColor alarm READ alarm CONSTANT)
    Q_PROPERTY(QColor alarmSurface READ alarmSurface CONSTANT)
    Q_PROPERTY(QColor playhead READ playhead CONSTANT)
    Q_PROPERTY(QColor bypass READ bypass CONSTANT)
    Q_PROPERTY(QColor assistantClaudeFill READ assistantClaudeFill CONSTANT)
    Q_PROPERTY(QColor graphWell READ graphWell CONSTANT)
    Q_PROPERTY(QColor graphBorder READ graphBorder CONSTANT)
    Q_PROPERTY(QColor graphGridMinor READ graphGridMinor CONSTANT)
    Q_PROPERTY(QColor graphGridMajor READ graphGridMajor CONSTANT)
    Q_PROPERTY(QColor graphZero READ graphZero CONSTANT)
    Q_PROPERTY(QColor graphAxisText READ graphAxisText CONSTANT)
    Q_PROPERTY(QColor graphText READ graphText CONSTANT)
    Q_PROPERTY(QColor graphCurveSum READ graphCurveSum CONSTANT)
    Q_PROPERTY(QColor graphPreFill READ graphPreFill CONSTANT)
    Q_PROPERTY(QColor graphPostLine READ graphPostLine CONSTANT)
    Q_PROPERTY(QColor graphLevel READ graphLevel CONSTANT)
    Q_PROPERTY(QColor graphThreshold READ graphThreshold CONSTANT)
    Q_PROPERTY(QColor graphBypass READ graphBypass CONSTANT)
    Q_PROPERTY(QColor graphPeak READ graphPeak CONSTANT)
    Q_PROPERTY(QColor graphNodeFace READ graphNodeFace CONSTANT)
    Q_PROPERTY(QColor graphStale READ graphStale CONSTANT)
    Q_PROPERTY(QColor graphBand0 READ graphBand0 CONSTANT)
    Q_PROPERTY(QColor graphBand1 READ graphBand1 CONSTANT)
    Q_PROPERTY(QColor graphBand2 READ graphBand2 CONSTANT)
    Q_PROPERTY(QColor graphBand3 READ graphBand3 CONSTANT)
    Q_PROPERTY(QColor graphBand4 READ graphBand4 CONSTANT)
    Q_PROPERTY(QColor graphBand5 READ graphBand5 CONSTANT)
    Q_PROPERTY(QColor graphBand6 READ graphBand6 CONSTANT)
    Q_PROPERTY(QColor graphBand7 READ graphBand7 CONSTANT)
    // Band 1..4 colours of the banded panel, low to high: the dark theme's
    // (bandLow..bandHigh) and the classic and light variants as lists.
    Q_PROPERTY(QColor bandLow READ bandLow CONSTANT)
    Q_PROPERTY(QColor bandLowMid READ bandLowMid CONSTANT)
    Q_PROPERTY(QColor bandHighMid READ bandHighMid CONSTANT)
    Q_PROPERTY(QColor bandHigh READ bandHigh CONSTANT)
    Q_PROPERTY(QVariantList bandColours READ bandColours CONSTANT)
    Q_PROPERTY(QVariantList bandColoursClassic READ bandColoursClassic CONSTANT)
    Q_PROPERTY(QVariantList bandColoursLight READ bandColoursLight CONSTANT)
    Q_PROPERTY(qreal bandFillAlpha READ bandFillAlpha CONSTANT)
    Q_PROPERTY(qreal bandFillSoloAlpha READ bandFillSoloAlpha CONSTANT)
    Q_PROPERTY(qreal bandDimAlpha READ bandDimAlpha CONSTANT)
    Q_PROPERTY(int bandStripHeight READ bandStripHeight CONSTANT)
    Q_PROPERTY(int bandPlotHeight READ bandPlotHeight CONSTANT)
    Q_PROPERTY(int bandHandleHit READ bandHandleHit CONSTANT)
    Q_PROPERTY(int bandHeaderHeight READ bandHeaderHeight CONSTANT)
    Q_PROPERTY(int bandColumnMin READ bandColumnMin CONSTANT)
    Q_PROPERTY(int bandColumnMax READ bandColumnMax CONSTANT)
    Q_PROPERTY(int bandKnobSize READ bandKnobSize CONSTANT)
    Q_PROPERTY(int bandGrWidth READ bandGrWidth CONSTANT)
    Q_PROPERTY(int bandGrHeight READ bandGrHeight CONSTANT)
    Q_PROPERTY(int insertSlotHeight READ insertSlotHeight CONSTANT)
    Q_PROPERTY(int insertCellMin READ insertCellMin CONSTANT)
    Q_PROPERTY(int insertCellMax READ insertCellMax CONSTANT)
    Q_PROPERTY(int insertPanelMinWidth READ insertPanelMinWidth CONSTANT)
    Q_PROPERTY(int insertPanelMaxWidth READ insertPanelMaxWidth CONSTANT)
    Q_PROPERTY(int stripNarrow READ stripNarrow CONSTANT)
    Q_PROPERTY(int stripRegular READ stripRegular CONSTANT)
    Q_PROPERTY(int stripExpanded READ stripExpanded CONSTANT)
    Q_PROPERTY(int stripWide READ stripWide CONSTANT)
    Q_PROPERTY(int faderSharePercent READ faderSharePercent CONSTANT)
    Q_PROPERTY(int faderShareExpandedPercent READ faderShareExpandedPercent CONSTANT)
    Q_PROPERTY(int stripMinSlots READ stripMinSlots CONSTANT)
    Q_PROPERTY(QColor meterWell READ meterWell CONSTANT)
    Q_PROPERTY(QColor highlight READ highlight CONSTANT)
    Q_PROPERTY(QColor shadow READ shadow CONSTANT)
    Q_PROPERTY(QColor selectionFill READ selectionFill CONSTANT)
    Q_PROPERTY(int space1 READ space1 CONSTANT)
    Q_PROPERTY(int space2 READ space2 CONSTANT)
    Q_PROPERTY(int space3 READ space3 CONSTANT)
    Q_PROPERTY(int space4 READ space4 CONSTANT)
    Q_PROPERTY(int space6 READ space6 CONSTANT)
    Q_PROPERTY(int radius READ radius CONSTANT)
    Q_PROPERTY(int radiusSmall READ radiusSmall CONSTANT)
    Q_PROPERTY(int textOverline READ textOverline CONSTANT)
    Q_PROPERTY(int textCaption READ textCaption CONSTANT)
    Q_PROPERTY(int textSmall READ textSmall CONSTANT)
    Q_PROPERTY(int textBody READ textBody CONSTANT)
    Q_PROPERTY(int textTitle READ textTitle CONSTANT)
    Q_PROPERTY(int textReadout READ textReadout CONSTANT)
    Q_PROPERTY(int textCounter READ textCounter CONSTANT)
    Q_PROPERTY(int textDisplay READ textDisplay CONSTANT)
    Q_PROPERTY(int transportHeight READ transportHeight CONSTANT)
    Q_PROPERTY(int toolbarHeight READ toolbarHeight CONSTANT)
    Q_PROPERTY(int barHeight READ barHeight CONSTANT)
    Q_PROPERTY(int barCollapsedHeight READ barCollapsedHeight CONSTANT)
    Q_PROPERTY(int rulerHeight READ rulerHeight CONSTANT)
    Q_PROPERTY(int trackHeaderWidth READ trackHeaderWidth CONSTANT)
    Q_PROPERTY(int trackHeight READ trackHeight CONSTANT)
    Q_PROPERTY(int paletteSize READ paletteSize CONSTANT)
    Q_PROPERTY(QString fontFamily READ fontFamily CONSTANT)

public:
    explicit ThemeObject(QObject* parent = nullptr) : QObject(parent) {}

    QColor sunken() const { return QColor::fromRgba(theme::kSunken); }
    QColor window() const { return QColor::fromRgba(theme::kWindow); }
    QColor panel() const { return QColor::fromRgba(theme::kPanel); }
    QColor raised() const { return QColor::fromRgba(theme::kRaised); }
    QColor hover() const { return QColor::fromRgba(theme::kHover); }
    QColor borderSubtle() const { return QColor::fromRgba(theme::kBorderSubtle); }
    QColor borderStrong() const { return QColor::fromRgba(theme::kBorderStrong); }
    QColor text() const { return QColor::fromRgba(theme::kText); }
    QColor textSecondary() const { return QColor::fromRgba(theme::kTextSecondary); }
    QColor textTertiary() const { return QColor::fromRgba(theme::kTextTertiary); }
    QColor textOnAccent() const { return QColor::fromRgba(theme::kTextOnAccent); }
    QColor accent() const { return QColor::fromRgba(theme::kAccent); }
    QColor brand() const { return QColor::fromRgba(theme::kBrand); }
    QColor record() const { return QColor::fromRgba(theme::kRecord); }
    QColor solo() const { return QColor::fromRgba(theme::kSolo); }
    QColor mute() const { return QColor::fromRgba(theme::kMute); }
    QColor marker() const { return QColor::fromRgba(theme::kMarker); }
    QColor automationVolume() const { return QColor::fromRgba(theme::kAutomationVolume); }
    QColor automationPan() const { return QColor::fromRgba(theme::kAutomationPan); }
    QColor automationTrim() const { return QColor::fromRgba(theme::kAutomationTrim); }
    QColor automationRead() const { return QColor::fromRgba(theme::kAutomationRead); }
    QColor input() const { return QColor::fromRgba(theme::kInput); }
    QColor caution() const { return QColor::fromRgba(theme::kCaution); }
    QColor toneWithin() const { return QColor::fromRgba(theme::kToneWithin); }
    QColor toneClose() const { return QColor::fromRgba(theme::kToneClose); }
    QColor toneBeyond() const { return QColor::fromRgba(theme::kToneBeyond); }
    QColor alarm() const { return QColor::fromRgba(theme::kAlarm); }
    QColor alarmSurface() const { return QColor::fromRgba(theme::kAlarmSurface); }
    QColor playhead() const { return QColor::fromRgba(theme::kPlayhead); }
    QColor bypass() const { return QColor::fromRgba(theme::kBypass); }
    QColor assistantClaudeFill() const { return QColor::fromRgba(theme::kAssistantClaudeFill); }
    QColor graphWell() const { return QColor::fromRgba(theme::kGraphWell); }
    QColor graphBorder() const { return QColor::fromRgba(theme::kGraphBorder); }
    QColor graphGridMinor() const { return QColor::fromRgba(theme::kGraphGridMinor); }
    QColor graphGridMajor() const { return QColor::fromRgba(theme::kGraphGridMajor); }
    QColor graphZero() const { return QColor::fromRgba(theme::kGraphZero); }
    QColor graphAxisText() const { return QColor::fromRgba(theme::kGraphAxisText); }
    QColor graphText() const { return QColor::fromRgba(theme::kGraphText); }
    QColor graphCurveSum() const { return QColor::fromRgba(theme::kGraphCurveSum); }
    QColor graphPreFill() const { return QColor::fromRgba(theme::kGraphPreFill); }
    QColor graphPostLine() const { return QColor::fromRgba(theme::kGraphPostLine); }
    QColor graphLevel() const { return QColor::fromRgba(theme::kGraphLevel); }
    QColor graphThreshold() const { return QColor::fromRgba(theme::kGraphThreshold); }
    QColor graphBypass() const { return QColor::fromRgba(theme::kGraphBypass); }
    QColor graphPeak() const { return QColor::fromRgba(theme::kGraphPeak); }
    QColor graphNodeFace() const { return QColor::fromRgba(theme::kGraphNodeFace); }
    QColor graphStale() const { return QColor::fromRgba(theme::kGraphStale); }
    QColor graphBand0() const { return QColor::fromRgba(theme::kGraphBands[0]); }
    QColor graphBand1() const { return QColor::fromRgba(theme::kGraphBands[1]); }
    QColor graphBand2() const { return QColor::fromRgba(theme::kGraphBands[2]); }
    QColor graphBand3() const { return QColor::fromRgba(theme::kGraphBands[3]); }
    QColor graphBand4() const { return QColor::fromRgba(theme::kGraphBands[4]); }
    QColor graphBand5() const { return QColor::fromRgba(theme::kGraphBands[5]); }
    QColor graphBand6() const { return QColor::fromRgba(theme::kGraphBands[6]); }
    QColor graphBand7() const { return QColor::fromRgba(theme::kGraphBands[7]); }
    QColor kindAudio() const { return QColor::fromRgba(theme::kKindAudio); }
    QColor kindAux() const { return QColor::fromRgba(theme::kKindAux); }
    QColor kindBus() const { return QColor::fromRgba(theme::kKindBus); }
    QColor kindMaster() const { return QColor::fromRgba(theme::kKindMaster); }
    QColor kindMidi() const { return QColor::fromRgba(theme::kKindMidi); }
    int kindBadgeSize() const { return theme::kKindBadgeSize; }
    QColor bandLow() const { return QColor::fromRgba(theme::kBandColours[0]); }
    QColor bandLowMid() const { return QColor::fromRgba(theme::kBandColours[1]); }
    QColor bandHighMid() const { return QColor::fromRgba(theme::kBandColours[2]); }
    QColor bandHigh() const { return QColor::fromRgba(theme::kBandColours[3]); }
    QVariantList bandColours() const { return colours(theme::kBandColours); }
    QVariantList bandColoursClassic() const { return colours(theme::kBandColoursClassic); }
    QVariantList bandColoursLight() const { return colours(theme::kBandColoursLight); }
    qreal bandFillAlpha() const { return theme::kBandFillAlpha; }
    qreal bandFillSoloAlpha() const { return theme::kBandFillSoloAlpha; }
    qreal bandDimAlpha() const { return theme::kBandDimAlpha; }
    int bandStripHeight() const { return theme::kBandStripHeight; }
    int bandPlotHeight() const { return theme::kBandPlotHeight; }
    int bandHandleHit() const { return theme::kBandHandleHit; }
    int bandHeaderHeight() const { return theme::kBandHeaderHeight; }
    int bandColumnMin() const { return theme::kBandColumnMin; }
    int bandColumnMax() const { return theme::kBandColumnMax; }
    int bandKnobSize() const { return theme::kBandKnobSize; }
    int bandGrWidth() const { return theme::kBandGrWidth; }
    int bandGrHeight() const { return theme::kBandGrHeight; }
    int insertSlotHeight() const { return theme::kInsertSlotHeight; }
    int insertCellMin() const { return theme::kInsertCellMin; }
    int insertCellMax() const { return theme::kInsertCellMax; }
    int insertPanelMinWidth() const { return theme::kInsertPanelMinWidth; }
    int insertPanelMaxWidth() const { return theme::kInsertPanelMaxWidth; }
    int stripNarrow() const { return theme::kStripNarrow; }
    int stripRegular() const { return theme::kStripRegular; }
    int stripExpanded() const { return theme::kStripExpanded; }
    int stripWide() const { return theme::kStripWide; }
    int faderSharePercent() const { return theme::kFaderSharePercent; }
    int faderShareExpandedPercent() const { return theme::kFaderShareExpandedPercent; }
    int stripMinSlots() const { return theme::kStripMinSlots; }
    QColor meterWell() const { return QColor::fromRgba(theme::kMeterWell); }
    QColor highlight() const { return QColor::fromRgba(theme::kHighlight); }
    QColor shadow() const { return QColor::fromRgba(theme::kShadow); }
    QColor selectionFill() const { return QColor::fromRgba(theme::kSelectionFill); }
    int space1() const { return theme::kSpace1; }
    int space2() const { return theme::kSpace2; }
    int space3() const { return theme::kSpace3; }
    int space4() const { return theme::kSpace4; }
    int space6() const { return theme::kSpace6; }
    int radius() const { return theme::kRadius; }
    int radiusSmall() const { return theme::kRadiusSmall; }
    int textOverline() const { return theme::kTextOverline; }
    int textCaption() const { return theme::kTextCaption; }
    int textSmall() const { return theme::kTextSmall; }
    int textBody() const { return theme::kTextBody; }
    int textTitle() const { return theme::kTextTitle; }
    int textReadout() const { return theme::kTextReadout; }
    int textCounter() const { return theme::kTextCounter; }
    int textDisplay() const { return theme::kTextDisplay; }
    int transportHeight() const { return theme::kTransportHeight; }
    int toolbarHeight() const { return theme::kToolbarHeight; }
    int barHeight() const { return theme::kBarHeight; }
    int barCollapsedHeight() const { return theme::kBarCollapsedHeight; }
    int rulerHeight() const { return theme::kRulerHeight; }
    int trackHeaderWidth() const { return theme::kTrackHeaderWidth; }
    int trackHeight() const { return theme::kTrackHeight; }
    QString fontFamily() const { return QString::fromLatin1(theme::kFontFamily); }

    // Palette colour `index` (theme::kRegionPalette), as a track or region
    // stores it; SessionModel::trackColours holds each track's index.
    Q_INVOKABLE QColor paletteColour(int index) const {
        return QColor::fromRgba(theme::region_colour(index));
    }
    Q_INVOKABLE QString paletteName(int index) const {
        return index >= 0 && index < theme::kRegionPaletteSize
                   ? QString::fromLatin1(theme::kPaletteNames[index])
                   : QString();
    }
    int paletteSize() const { return theme::kRegionPaletteSize; }

private:
    static QVariantList colours(const uint32_t (&four)[4]) {
        QVariantList out;
        for (uint32_t c : four) out << QColor::fromRgba(c);
        return out;
    }
};

}  // namespace sonora::ui

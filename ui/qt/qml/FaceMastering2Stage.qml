// SPDX-License-Identifier: GPL-3.0-or-later
//
// The open stage of AS Mastering: what it is for, why Master set it as it did,
// and every one of its controls with its value, eleven to a row.
import QtQuick
import Sonora
import "FaceMastering2.js" as M

Rectangle {
    id: panel
    required property FaceBridge face
    property int stage: 4
    property string reason: ""
    property string summary: ""
    property var fixes: []
    property color ink: "#efe6c8"
    readonly property var spec: M.stages[stage]
    readonly property string inputText: {
        const m = face.meterValues["input_state"]
        if (m === undefined || m.valid !== true) return "Play the mix to check how it arrives."
        return m.value >= 1.5 ? "The mix arrives clipped: export it again without a limiter on it."
             : m.value >= 0.5 ? "The mix arrives already limited: export it before the limiter."
             : "The mix arrives clean: neither clipped nor limited."
    }

    objectName: "m2Stage"
    width: 832; height: 186; radius: 4
    color: "#1a1f24"
    border.color: "#0d1013"

    Text {
        id: title
        objectName: "m2StageTitle"
        x: 10; y: 7
        text: (panel.stage + 1) + "  " + panel.spec.name
        color: panel.ink
        font { family: Theme.fontFamily; pixelSize: 14; weight: Font.Bold }
    }
    Text {
        x: 160; y: 9; width: panel.width - 170
        elide: Text.ElideRight
        text: panel.spec.what
        color: panel.ink; opacity: 0.7
        font { family: Theme.fontFamily; pixelSize: 11 }
    }
    Text {
        objectName: "m2StageReason"
        x: 10; y: 27; width: panel.width - 20
        elide: Text.ElideRight
        text: panel.reason !== "" ? "Why: " + panel.reason : "Why: not measured yet. Press Master, or set it by hand."
        color: panel.reason !== "" ? "#e8b65a" : panel.ink
        opacity: panel.reason !== "" ? 1 : 0.55
        font { family: Theme.fontFamily; pixelSize: 11 }
        HoverHandler { id: reasonHover }
        Tip {
            scale: 1 / panel.face.drawScale
            transformOrigin: Item.Top
            text: panel.reason
            shown: reasonHover.hovered && panel.reason !== ""
            delay: 500
        }
    }
    Grid {
        x: 3; y: 50
        columns: 11
        rowSpacing: 4
        Repeater {
            model: panel.spec.cells
            FaceMastering2Cell {
                required property var modelData
                face: panel.face
                param: modelData.key
                label: modelData.label
                unit: modelData.unit !== undefined ? modelData.unit : ""
                ink: panel.ink
            }
        }
    }
    // The analysis has nothing to set: it says what was found.
    Text {
        objectName: "m2StageFound"
        visible: panel.stage === 1
        x: 10; y: 52; width: panel.width - 20; height: panel.height - 60
        wrapMode: Text.WordWrap
        elide: Text.ElideRight
        text: {
            const out = [panel.inputText]
            if (panel.summary !== "") out.push(panel.summary)
            if (panel.fixes.length > 0) out.push("To fix in the mix, better there than here:")
            for (let i = 0; i < panel.fixes.length; ++i) out.push("  " + (i + 1) + ". " + panel.fixes[i])
            return out.join("\n")
        }
        color: panel.ink
        font { family: Theme.fontFamily; pixelSize: 12 }
    }
}

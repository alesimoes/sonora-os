// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which strip Sonora Loudness listens to: Off, the Master, a bus or a track
// (ADR-0354: the engine runs one tap, so exactly one source at a time). The
// list is the model's; the field shows the current one. Choosing another
// resets the tap's integrated figure and range, which the engine does.
import QtQuick
import Sonora
import ".."

Item {
    id: sel
    // [{ kind: "off"|"master"|"bus"|"track", id: int, label: string }, ...]
    property var sources: []
    property string kind: "off"
    property int sourceId: -1
    property Item popupParent: null
    property color ink: "#aeb5ae"
    signal chosen(string pickedKind, int pickedId)

    readonly property var labels: {
        const out = []
        for (let i = 0; i < sources.length; ++i) out.push(sources[i].label)
        return out
    }
    readonly property int current: {
        for (let i = 0; i < sources.length; ++i)
            if (sources[i].kind === kind && (kind === "off" || kind === "master" || sources[i].id === sourceId)) return i
        return -1
    }
    implicitWidth: 260
    implicitHeight: 26

    PlateLabel {
        id: cap
        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
        text: "Source"
        ink: sel.ink
    }
    ChoiceDropDown {
        objectName: "loudnessSourceDrop"
        anchors { left: cap.right; leftMargin: Theme.space2; right: parent.right; top: parent.top; bottom: parent.bottom }
        key: "Monitored source"
        labels: sel.labels.length > 0 ? sel.labels : ["No sources"]
        current: sel.current
        popupParent: sel.popupParent
        onPicked: (index) => {
            if (index >= 0 && index < sel.sources.length)
                sel.chosen(sel.sources[index].kind, sel.sources[index].id)
        }
        // Alt-click is the default value of every control: here, the Master.
        onReset: sel.chosen("master", -1)
    }
}

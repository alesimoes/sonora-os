// SPDX-License-Identifier: GPL-3.0-or-later
//
// What stands where a head's front was while HEAD is off (ADR-0417 section 10):
// a dark strip with the insert's own IN switch and a line that says what plays.
// None of the amplifier's controls: they would move nothing. HEAD itself is by
// the cabinet's switch (FaceCabRig), in the same place on and off.
import QtQuick
import Sonora

Item {
    id: strip
    required property FaceBridge face
    property bool bypassed: false
    signal bypassClicked()
    readonly property bool cabinetOn: face.now("cab").step === 1

    objectName: "faceHeadOff"
    width: 900
    height: 84

    Rectangle {
        x: 18; y: 6; width: 864; height: 72; radius: 8
        color: "#1b1a19"
        border.color: "#000000"
    }
    Text {
        x: 40; y: 18
        text: "AS Amp"
        color: "#d7d9de"
        font { family: Theme.fontFamily; pixelSize: 20; weight: Font.Bold }
    }
    Text {
        x: 40; y: 48
        text: "HEAD OFF"
        color: "#e8a13a"
        font { family: Theme.fontFamily; pixelSize: 11; weight: Font.Bold; letterSpacing: 1.4 }
    }
    Text {
        objectName: "faceHeadOffWords"
        x: 190; y: 6; width: 540; height: 72
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.WordWrap
        text: strip.cabinetOn ? "The amplifier is out. The track goes straight into the cabinet and its microphone: "
                                + "for a guitar recorded with its distortion."
                              : "The amplifier and the cabinet are out. The track passes as it is."
        color: "#d7d9de"
        font { family: Theme.fontFamily; pixelSize: 12 }
    }
    FaceCabPush {
        objectName: "faceHeadOffIn"
        x: 746; y: 28; width: 122
        label: strip.bypassed ? "Bypassed" : "In"
        held: !strip.bypassed
        onPicked: strip.bypassClicked()
    }
}

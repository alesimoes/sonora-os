// SPDX-License-Identifier: GPL-3.0-or-later
//
// The colours of the console units' faces, classic or modern (the tokens of
// docs/design/console-channel). One per face that paints them; `modern` is
// the operator's choice (InsertModel.consoleModern).
import QtQuick

QtObject {
    property bool modern: false
    readonly property color panelTop: modern ? "#22262c" : "#55585c"
    readonly property color panelBottom: modern ? "#1a1d22" : "#424548"
    readonly property color ink: modern ? "#e8ebef" : "#f1efe6"
    readonly property color rule: modern ? "#2b3138" : "#47000000"
    // AS Console EQ's slate module and its response drawer.
    readonly property color eqTop: modern ? "#232b33" : "#63757f"
    readonly property color eqBottom: modern ? "#1b2229" : "#4a5a64"
    readonly property color accent: modern ? "#3fc1b0" : "#ffd34d"
    readonly property color drawer: modern ? "#171a1f" : "#2b3238"
    readonly property color drawerEdge: modern ? "#2b3138" : "#14181b"
    readonly property color drawerInk: modern ? "#e8ebef" : "#e6e9e6"
    readonly property color well: modern ? "#0c0e11" : "#171b1e"
    readonly property color capDrive: modern ? "#c24a4a" : "#a52a2a"
    readonly property color capGrey: modern ? "#6f7a84" : "#a9b0b3"
    readonly property color capHpf: modern ? "#4a86c4" : "#3f6f9f"
    readonly property color bandHp: modern ? "#7ec8f2" : "#9fc4e8"
    readonly property color capWhite: modern ? "#8b939c" : "#d9d7cf"
    readonly property color capFilter: modern ? "#6c737b" : "#8d8a80"
    readonly property color capGate: modern ? "#4f8f70" : "#5f8f6a"
    readonly property color capHf: modern ? "#c95750" : "#b3362f"
    readonly property color capHmf: modern ? "#4aa567" : "#3c8a50"
    readonly property color capLmf: modern ? "#4a83c4" : "#33689f"
    readonly property color capLf: modern ? "#9a7260" : "#6b4a3a"
    readonly property color screen: modern ? "#0c0e11" : "#10161a"
    readonly property color screenEdge: modern ? "#2b3138" : "#05080a"
    readonly property color screenInk: modern ? "#8d96a0" : "#8fa0a8"
    readonly property color grid: modern ? "#1c2026" : "#1f2a30"
    readonly property color zero: modern ? "#5b636d" : "#46555d"
    readonly property color curve: modern ? "#3fc1b0" : "#f2c25a"
    readonly property color bandLf: modern ? "#e8b04b" : "#d9a27c"
    readonly property color bandLmf: modern ? "#7ec8f2" : "#74b3e8"
    readonly property color bandHmf: modern ? "#4cc38a" : "#72d18c"
    readonly property color bandHf: modern ? "#ff7a90" : "#ff8a80"
}

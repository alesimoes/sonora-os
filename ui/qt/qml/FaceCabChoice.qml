// SPDX-License-Identifier: GPL-3.0-or-later
//
// A choice list of the cabinet inside AS Amp: the parameter `param`, except
// "cab_shape", which is the CABINET list over two parameters: the owner gives
// its labels and handles chosen() and back().
import QtQuick
import Sonora

ChoiceDropDown {
    id: pickList
    required property Item host
    required property string param
    signal chosen(int index)
    signal back()
    objectName: "faceCabRigChoice_" + param
    width: 196; height: 26
    key: param
    labels: pickList.host.face.spec(param).choices
    current: pickList.host.face.now(param).step
    popupParent: pickList.host.popupParent
    wheelSteps: pickList.host.face.wheelEnabled
    onPicked: (i) => {
        if (pickList.param === "cab_shape") pickList.chosen(i)
        else pickList.host.face.pick(pickList.param, i)
    }
    onReset: {
        if (pickList.param === "cab_shape") pickList.back()
        else pickList.host.face.reset(pickList.param)
    }
}

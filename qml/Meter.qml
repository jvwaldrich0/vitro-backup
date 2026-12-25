// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// How far something is.
Rectangle {
    id: meter
    property real part: 0
    property int level: 0 // 1: a warning, 2: worse
    implicitHeight: 6
    radius: height / 2
    color: Theme.track
    Rectangle {
        width: Math.max(parent.height, parent.width * Math.min(1, meter.part))
        height: parent.height
        radius: parent.radius
        color: meter.level === 2 ? Theme.danger : meter.level === 1 ? Theme.warning : Theme.accent
        Behavior on width { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
    }
}

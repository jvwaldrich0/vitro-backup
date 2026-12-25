// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// A setting: its name, what it means, and the way to change it at the right.
Item {
    id: line
    property string text
    property string note
    property color tint: Theme.text
    default property alias content: right.data
    width: parent?.width ?? 0
    implicitHeight: Math.max(words.height, right.height, 24)
    Column {
        id: words
        width: parent.width - right.width - (right.width ? 12 : 0)
        anchors.verticalCenter: parent.verticalCenter
        spacing: 1
        Text { width: parent.width; wrapMode: Text.Wrap; text: line.text; textFormat: Text.PlainText; color: line.tint; font.pixelSize: 13 }
        Text { visible: text !== ""; width: parent.width; wrapMode: Text.Wrap; text: line.note; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 11 }
    }
    Row { id: right; anchors { right: parent.right; verticalCenter: parent.verticalCenter } spacing: 8 }
}

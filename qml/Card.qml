// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Things that belong together, with a title.
Rectangle {
    id: card
    property string title
    property color tint: Theme.edge
    default property alias content: column.data
    width: parent?.width ?? 0
    implicitHeight: column.height + 28
    radius: 16
    color: Theme.card
    border.color: tint
    Column {
        id: column
        x: 16
        y: 14
        width: parent.width - 32
        spacing: 10
        Text { visible: text !== ""; width: parent.width; wrapMode: Text.Wrap; text: card.title; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 14; weight: Font.DemiBold } }
    }
}

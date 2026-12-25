// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// A long list to look through, such as what isn't kept.
Sheet {
    id: sheet
    required property var app
    property string text
    property var rows: [] // [{ name, note, at }]
    property int count: rows.length // there can be more than are listed
    property string action // for each of them
    property var run: null
    z: 30
    light: true
    cardWidth: 620
    onDismissed: app.rest()
    onAccepted: dismiss()
    function list(title, text, rows, options) {
        sheet.title = title;
        sheet.text = text;
        sheet.rows = rows;
        sheet.count = options?.count ?? rows.length;
        sheet.action = options?.action ?? "";
        sheet.run = options?.run ?? null;
        sheet.glyph = options?.glyph ?? "description";
        open = true;
    }
    Words { visible: text !== ""; text: sheet.text }
    ListView {
        id: view
        width: parent.width
        height: Math.min(contentHeight, Math.max(120, sheet.height - 260))
        model: sheet.rows
        clip: true
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            width: view.width - 8
            height: words.height + 12
            radius: 9
            color: Theme.row
            Column {
                id: words
                x: 10
                width: parent.width - 20 - (button.visible ? button.width + 8 : 0) - (at.text ? at.width + 8 : 0)
                anchors.verticalCenter: parent.verticalCenter
                Text { width: parent.width; elide: Text.ElideMiddle; text: row.modelData.name; textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 12 }
                Text { visible: text !== ""; width: parent.width; elide: Text.ElideRight; text: row.modelData.note ?? ""; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 11 }
            }
            Text { id: at; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } text: row.modelData.at ?? ""; textFormat: Text.PlainText; color: Theme.dim; font { pixelSize: 11; features: ({ "tnum": 1 }) } }
            Chip { id: button; visible: sheet.action !== ""; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } implicitHeight: 24; text: sheet.action; onClicked: { sheet.run(row.modelData); sheet.rows = sheet.rows.filter((r, i) => i !== row.index); if (!sheet.rows.length) sheet.dismiss(); } }
        }
        Thumb { list: view }
    }
    Words { visible: sheet.count > sheet.rows.length; text: qsTr("And %n more.", "", sheet.count - sheet.rows.length) }
    buttons: [
        PillButton { primary: true; text: qsTr("Done"); onClicked: sheet.dismiss() },
        PillButton { visible: sheet.rows.length > 0; glyph: "content-copy"; text: qsTr("Copy the list"); onClicked: sheet.app.desk.copy(sheet.rows.map(r => r.name).join("\n")) }
    ]
}

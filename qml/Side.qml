// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The pages, and how things are.
Item {
    id: side
    required property var app
    readonly property var state_: app.desk.state
    component Row_: Rectangle {
        id: row
        property string glyph
        property string name
        property string page
        readonly property bool on: side.app.page === page
        width: side.width
        height: 34
        radius: 10
        color: on ? Qt.alpha(Theme.accent, Theme.dark ? 0.26 : 0.18) : area.containsMouse ? Theme.hover : "transparent"
        border.width: activeFocus ? 2 : 0
        border.color: Theme.accent
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: name
        Accessible.selected: on
        Accessible.onPressAction: side.app.go(page)
        Keys.onSpacePressed: side.app.go(page)
        Keys.onReturnPressed: side.app.go(page)
        Glyph { x: 9; y: 9; size: 16; name: row.glyph; color: row.on ? Theme.accent : Theme.dim }
        Text { x: 34; width: parent.width - 44; height: 34; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight; text: row.name; color: Theme.text; font.pixelSize: 13 }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: side.app.go(row.page) }
    }
    Column {
        width: parent.width
        spacing: 2
        Row_ { visible: side.app.made; glyph: "shield"; name: qsTr("Overview"); page: "overview" }
        Row_ { visible: !side.app.made; glyph: "shield"; name: qsTr("Welcome"); page: "welcome" }
        Row_ { visible: side.app.made || side.state_.other === true; glyph: "restore-page"; name: qsTr("Restore"); page: "restore" }
        Row_ { visible: side.app.made; glyph: "settings"; name: qsTr("Settings"); page: "settings" }
    }
    Rectangle {
        visible: side.app.made
        anchors.bottom: parent.bottom
        width: parent.width
        height: now.height + 22
        radius: 14
        color: Theme.card
        border.color: Theme.edge
        Column {
            id: now
            x: 12
            y: 11
            width: parent.width - 24
            spacing: 5
            Row {
                spacing: 7
                Rectangle { width: 8; height: 8; radius: 4; anchors.verticalCenter: parent.verticalCenter; color: side.state_.say ? Theme.warning : side.state_.good ? Theme.good : Theme.faint }
                Text { width: now.width - 15; elide: Text.ElideRight; text: side.state_.job?.kind ? qsTr("Working…") : side.state_.good ? side.app.desk.ago(side.state_.good) : qsTr("No backup yet"); color: Theme.text; font { pixelSize: 12; weight: Font.Medium } }
            }
            Meter { visible: (side.state_.percent ?? -1) >= 0; width: parent.width; height: 4; part: (side.state_.percent ?? 0) / 100 }
            Text { width: parent.width; elide: Text.ElideMiddle; text: side.state_.target ?? ""; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 11 }
        }
    }
}

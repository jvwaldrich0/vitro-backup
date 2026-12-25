// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Before there is a plan: make one, or get something back.
Page {
    id: welcome
    required property var app
    readonly property bool engine: app.desk.state.engine !== false
    widest: 560
    Item { width: 1; height: Math.max(0, (welcome.height - 470) / 3) }
    Glyph { anchors.horizontalCenter: parent.horizontalCenter; size: 54; name: "shield"; color: Theme.accent }
    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("Your files, a second time"); color: Theme.text; font { pixelSize: 24; weight: Font.DemiBold } }
    Words { horizontalAlignment: Text.AlignHCenter; font.pixelSize: 13; text: qsTr("Encrypted backups on a disk, in a folder or on another computer, by themselves, and an easy way to get each file back. Nothing is copied until you say what and where.") }
    Item { width: 1; height: 6 }
    Card {
        visible: !welcome.engine
        tint: Qt.alpha(Theme.warning, 0.5)
        title: qsTr("restic is missing")
        Words { text: qsTr("It is the program that encrypts and stores the backups. This command installs it:") }
        Line { text: "sudo pacman -S restic"; GlyphButton { glyph: "content-copy"; label: qsTr("Copy the command"); onClicked: { welcome.app.desk.copy("sudo pacman -S restic"); welcome.app.toast(qsTr("The command was copied"), "content-copy"); } } }
        PillButton { glyph: "refresh"; text: qsTr("It is there now"); onClicked: welcome.app.desk.tell("Close") }
    }
    component Way: Rectangle {
        id: way
        property string glyph
        property string name
        property string note
        signal clicked
        width: parent.width
        height: 74
        radius: 16
        opacity: enabled ? 1 : 0.5
        color: area.containsMouse ? Theme.hover : Theme.card
        border.width: activeFocus ? 2 : 1
        border.color: activeFocus ? Theme.accent : Theme.edge
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: name
        Accessible.description: note
        Accessible.onPressAction: clicked()
        Keys.onSpacePressed: clicked()
        Keys.onReturnPressed: clicked()
        Rectangle { x: 16; width: 42; height: 42; radius: 13; anchors.verticalCenter: parent.verticalCenter; color: Qt.alpha(Theme.accent, 0.2); Glyph { anchors.centerIn: parent; size: 22; name: way.glyph; color: Theme.accent } }
        Column {
            x: 72
            width: parent.width - 108
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: way.name; color: Theme.text; font { pixelSize: 14; weight: Font.DemiBold } }
            Words { text: way.note }
        }
        Glyph { anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter } name: "chevron-right"; color: Theme.faint }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: way.clicked() }
    }
    Way { enabled: welcome.engine; focus: true; glyph: "shield"; name: qsTr("Set up backups"); note: qsTr("What, where, how often, and the password"); onClicked: welcome.app.go("setup") }
    Way { enabled: welcome.engine; glyph: "restore-page"; name: qsTr("Restore from backups that exist"); note: qsTr("On a new computer, or from another one. It needs the disk and the password."); onClicked: welcome.app.openOther() }
}

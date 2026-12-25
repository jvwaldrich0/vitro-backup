// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The recovery sheet: it is printed, saved or written down, and a part of it typed to be sure that somebody has it.
Column {
    id: recovery
    required property var app
    property var target: ({})
    property string password
    property bool asks: true // for a part of it
    property bool taken: false // it was printed, saved or written down
    readonly property bool hidden: asks && taken // it is typed from the paper, not from here
    readonly property var groups: password.split("-")
    readonly property bool kept: taken && plain(second.text) === groups[1] + groups[4]
    signal done
    spacing: 12
    function plain(text) { return text.toLowerCase().replace(/[^a-z0-9]/g, ""); }
    Card {
        tint: Qt.alpha(Theme.warning, 0.5)
        title: qsTr("Without this password the backups are lost")
        Words { text: qsTr("They are encrypted, and nobody can open them without it: not the maker of this program, not a new computer, not you. The wallet of this computer keeps it, but on the day when you need the backups this computer may be gone.") }
        Rectangle {
            width: parent.width
            height: word.height + 26
            radius: 12
            color: Theme.field
            border.color: Theme.line
            TextEdit { id: word; x: 14; y: 13; width: parent.width - 28; readOnly: true; selectByMouse: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WrapAnywhere; text: recovery.hidden ? recovery.password.replace(/[^-]/g, "•") : recovery.password; textFormat: TextEdit.PlainText; color: Theme.text; selectionColor: Qt.alpha(Theme.accent, 0.5); font { family: "monospace"; pixelSize: recovery.width > 560 ? 19 : 16; weight: Font.DemiBold } Accessible.name: qsTr("Password") }
        }
        Words { text: qsTr("Put it on paper or on another device. The sheet also says where the backups are and how to open them without this program.") }
        Flow {
            width: parent.width
            spacing: 8
            PillButton { glyph: "print"; text: qsTr("Print the sheet…"); onClicked: recovery.app.desk.print(recovery.target, recovery.password, ok => { if (ok) recovery.took(); }) }
            PillButton { glyph: "download"; text: qsTr("Save the sheet…"); onClicked: recovery.app.saveFile(qsTr("Recovery sheet") + ".pdf", file => { const problem = recovery.app.desk.write(file, recovery.target, recovery.password); problem ? recovery.app.toast(problem, "error") : recovery.saved(); }) }
            PillButton { visible: recovery.asks && !recovery.taken; glyph: "edit"; text: qsTr("I wrote it down"); onClicked: recovery.took() }
            PillButton { visible: recovery.hidden; glyph: "visibility"; text: qsTr("Show it again"); onClicked: { recovery.taken = false; second.text = ""; } }
            PillButton { visible: !recovery.asks; glyph: "content-copy"; text: qsTr("Copy the password"); onClicked: { recovery.app.desk.copy(recovery.password, true); recovery.app.toast(qsTr("The password was copied"), "content-copy"); } }
        }
    }
    function took() { taken = true; if (asks) Qt.callLater(() => second.input.forceActiveFocus()); }
    function saved() { app.toast(qsTr("The sheet is saved. Now take it to another device: on this one it would be lost together with your files."), "check-circle"); took(); }
    Card {
        visible: recovery.asks && recovery.taken
        title: qsTr("Do you have it?")
        Words { text: qsTr("Type the second and the fifth group of the password, from the paper or the other device.") }
        TextBox { id: second; width: parent.width; fixed: true; atRight: false; room: 30; hint: "·····-·····"; onAccepted: if (recovery.kept) recovery.done(); Glyph { visible: recovery.kept; anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } size: 18; name: "check-circle"; color: Theme.good } }
    }
}

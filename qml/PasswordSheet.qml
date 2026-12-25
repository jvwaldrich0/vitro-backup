// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// When the wallet lost the password.
Sheet {
    id: sheet
    required property var app
    property bool working: false
    glyph: "key"
    title: qsTr("The password of the backups")
    subtitle: qsTr("It is on the recovery sheet")
    first: word.input
    onDismissed: app.rest()
    onAccepted: go()
    onOpenChanged: if (!open) word.text = ""
    function go() {
        if (!word.text || working)
            return;
        working = true;
        app.desk.askWith("Password", [], word.text, answer => {
            working = false;
            if (answer.result !== "")
                return app.toast(app.desk.words(answer.result), "error");
            open = false;
            app.rest();
            app.toast(answer.wallet ? qsTr("It is right, but no wallet keeps it. It is forgotten when you log out.") : qsTr("It is right, and in the wallet now."), answer.wallet ? "warning" : "check-circle");
        });
    }
    TextBox { id: word; width: parent.width; fixed: true; atRight: false; secret: !look.active; room: 30; hint: qsTr("Password"); onAccepted: sheet.go(); GlyphButton { id: look; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } glyph: "visibility"; label: qsTr("Show it"); onClicked: active = !active } }
    buttons: [
        PillButton { primary: true; enabled: word.text !== "" && !sheet.working; text: sheet.working ? qsTr("One moment…") : qsTr("Use it"); onClicked: sheet.go() },
        PillButton { text: qsTr("Cancel"); onClicked: sheet.dismiss() }
    ]
}

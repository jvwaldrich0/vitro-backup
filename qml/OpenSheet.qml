// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Backups that exist somewhere: of a computer that is gone, for instance. Nothing is written there.
Sheet {
    id: sheet
    required property var app
    property bool working: false
    glyph: "restore-page"
    cardWidth: 560
    title: qsTr("Restore from backups that exist")
    subtitle: qsTr("The place and the password are on the recovery sheet")
    onDismissed: app.rest()
    onAccepted: go()
    onOpenChanged: if (open) app.desk.refresh(); else word.text = ""
    function go() {
        if (!place.good || !word.text || working)
            return;
        working = true;
        app.desk.askWith("Open", [place.target], word.text, answer => {
            working = false;
            if (answer.result !== "")
                return app.toast(app.desk.words(answer.result), "error");
            open = false;
            app.go("restore");
        });
    }
    PlaceForm { id: place; width: parent.width; app: sheet.app; existing: true }
    TextBox { id: word; width: parent.width; fixed: true; atRight: false; secret: !look.active; room: 30; hint: qsTr("Password"); onAccepted: sheet.go(); GlyphButton { id: look; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } glyph: "visibility"; label: qsTr("Show it"); onClicked: active = !active } }
    buttons: [
        PillButton { primary: true; enabled: place.good && word.text !== "" && !sheet.working; text: sheet.working ? qsTr("One moment…") : qsTr("Open"); onClicked: sheet.go() },
        PillButton { text: qsTr("Cancel"); onClicked: sheet.dismiss() }
    ]
}

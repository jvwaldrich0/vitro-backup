// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The plan after it was made. Changes hold from the next backup on.
Page {
    id: page
    required property var app
    readonly property var desk: app.desk
    property var draft: Object.assign({}, desk.plan)
    property bool open: false // what is kept: that takes a walk through everything
    function change(what) {
        draft = Object.assign({}, draft, what);
        wait.restart();
    }
    function save() { wait.stop(); desk.ask("Save", [draft], answer => { if (answer.result !== "") app.toast(desk.words(answer.result) + (answer.detail ? "\n" + answer.detail : ""), "error"); desk.refresh(); }); }
    function preview() {
        desk.ask("Preview", [draft], answer => {
            if (answer.result !== "")
                return app.toast(desk.words(answer.result), "error");
            if (answer.refused === "clock")
                return app.toast(qsTr("The clock of this computer doesn't fit to the times of the backups, so none is deleted."), "warning");
            const rows = answer.leaving.map(s => ({ name: desk.date(s.time), at: s.bytes >= 0 ? desk.size(s.bytes) : "", note: s.complete ? "" : qsTr("incomplete") }));
            rows.length ? app.list(qsTr("%n backup(s) go with the next one", "", rows.length), qsTr("%n stay(s).", "", answer.stay), rows, { glyph: "delete" }) : app.toast(qsTr("With these rules all of them stay."), "check-circle");
        });
    }
    Timer { id: wait; interval: 500; onTriggered: page.save() }
    Connections { target: page.desk; function onPlanChanged() { if (!wait.running) page.draft = Object.assign({}, page.desk.plan); } }
    Component.onDestruction: if (wait.running) save()

    WhenForm { width: parent.width; app: page.app; draft: page.draft; onEdited: change => page.change(change) }
    Flow {
        width: parent.width
        spacing: 8
        PillButton { visible: page.draft.clean; glyph: "visibility"; text: qsTr("Which ones would go now?"); onClicked: page.preview() }
        PillButton { glyph: "folder"; visible: !page.open; text: qsTr("What is kept…"); onClicked: page.open = true }
    }
    Loader { width: parent.width; active: page.open; visible: active; sourceComponent: WhatForm { app: page.app; draft: page.draft; onEdited: change => page.change(change) } }
    Card {
        title: qsTr("The backups")
        Line { text: page.desk.state.target ?? ""; note: page.desk.state.checkedAt ? qsTr("Checked %1").arg(page.desk.ago(page.desk.state.checkedAt)) : qsTr("Not checked yet") }
        Flow {
            width: parent.width
            spacing: 8
            PillButton { enabled: !page.desk.state.job?.kind; glyph: "fact-check"; text: qsTr("Check every byte"); onClicked: { page.desk.tell("Check", [true]); page.app.go("overview"); } }
            PillButton { enabled: !page.desk.state.job?.kind; glyph: "build"; text: qsTr("Repair"); onClicked: page.app.repair() }
        }
    }
    Card {
        title: qsTr("The password")
        Words { text: qsTr("The wallet of this computer keeps it for the backups. The recovery sheet is for the day when this computer is gone.") }
        Flow {
            width: parent.width
            spacing: 8
            PillButton { glyph: "key"; text: qsTr("Show the recovery sheet…"); onClicked: page.app.showSheet() }
            PillButton { glyph: "edit"; text: qsTr("Type it again…"); onClicked: page.app.typePassword() }
        }
    }
    Card {
        title: qsTr("Other backups")
        Words { text: qsTr("Look into backups of another computer, or into old ones of this one, and take files out of them. The plan here stays as it is.") }
        PillButton { glyph: "restore-page"; text: qsTr("Open other backups…"); onClicked: page.app.openOther() }
    }
    Card {
        title: qsTr("No more backups")
        Words { text: qsTr("The plan and the password in the wallet are deleted. The backups that exist stay where they are, and the recovery sheet opens them.") }
        PillButton { enabled: !page.desk.state.job?.kind; danger: true; glyph: "stop-circle"; text: qsTr("Stop making backups…"); onClicked: page.app.ask(qsTr("Stop making backups?"), qsTr("Do you have the recovery sheet? After this it is the only place with the password."), [{ name: qsTr("Stop making backups"), note: qsTr("The ones that exist stay"), glyph: "stop-circle", danger: true, act: () => { page.desk.tell("Leave"); page.app.go("welcome"); } }], "warning") }
    }
    Words { horizontalAlignment: Text.AlignHCenter; text: "Vitro Backup " + Qt.application.version }
}

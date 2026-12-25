// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The way to the first backup: what, where, when, and the password that has to be kept elsewhere.
Item {
    id: setup
    required property var app
    property int step: 0
    property var draft: Object.assign({}, app.desk.plan)
    property string password
    property bool working: false
    readonly property var names: [qsTr("What"), qsTr("Where"), qsTr("When"), qsTr("Password")]
    readonly property bool existing: place.found?.exists === true
    readonly property bool may: step === 0 ? draft.sources.length > 0 && what.survey.files > 0 && !what.counting : step === 1 ? place.good : step === 2 ? true : !working && (existing ? typed.text !== "" : recovery.kept)
    function change(what) { draft = Object.assign({}, draft, what); }
    function back() { step > 0 ? step-- : app.page = "welcome"; }
    function next() {
        if (!may)
            return;
        if (step < 3)
            return void step++;
        working = true;
        app.desk.askWith("Setup", [Object.assign({}, draft, { target: place.target })], existing ? typed.text : password, answer => {
            working = false;
            if (answer.result !== "")
                return app.toast(app.desk.words(answer.result) + (answer.detail ? "\n" + answer.detail : ""), "error");
            password = "";
            typed.text = "";
            app.go("overview");
            app.desk.tell("Backup");
        });
    }
    onStepChanged: { if (step === 3 && !password) password = app.desk.generate(); pages.itemAt(step)?.forceActiveFocus(); }

    Row { // the steps
        id: steps
        anchors.horizontalCenter: parent.horizontalCenter
        y: 2
        spacing: 6
        Repeater {
            model: setup.names
            Row {
                id: mark
                required property string modelData
                required property int index
                spacing: 6
                Rectangle { visible: mark.index > 0; width: setup.width > 560 ? 26 : 8; height: 1; anchors.verticalCenter: parent.verticalCenter; color: Theme.line }
                Rectangle {
                    width: 22
                    height: 22
                    radius: 11
                    color: mark.index <= setup.step ? Theme.accent : Theme.action
                    Text { anchors.centerIn: parent; visible: mark.index >= setup.step; text: mark.index + 1; color: mark.index === setup.step ? "#ffffff" : Theme.dim; font { pixelSize: 11; weight: Font.DemiBold } }
                    Glyph { anchors.centerIn: parent; visible: mark.index < setup.step; size: 14; name: "check"; color: "#ffffff" }
                }
                Text { visible: setup.width > 440 || mark.index === setup.step; anchors.verticalCenter: parent.verticalCenter; text: mark.modelData; color: mark.index === setup.step ? Theme.text : Theme.dim; font { pixelSize: 12; weight: mark.index === setup.step ? Font.DemiBold : Font.Normal } }
            }
        }
    }
    QtObject { id: pages; function itemAt(i) { return [first, second, third, fourth][i]; } }
    component Step: Page { anchors { fill: parent; topMargin: 36; bottomMargin: 52 } }
    component Title: Text { width: parent.width; wrapMode: Text.Wrap; color: Theme.text; font { pixelSize: 20; weight: Font.DemiBold } }
    Step {
        id: first
        visible: setup.step === 0
        Title { text: qsTr("What do you want to keep?") }
        WhatForm { id: what; width: parent.width; app: setup.app; draft: setup.draft; onEdited: change => setup.change(change) }
    }
    Step {
        id: second
        visible: setup.step === 1
        Title { text: qsTr("Where shall the backups be?") }
        Words { text: qsTr("Best on a disk that isn't always connected, or on another computer. Everything is encrypted before it gets there.") }
        PlaceForm { id: place; width: parent.width; app: setup.app; sources: setup.draft.sources }
    }
    Step {
        id: third
        visible: setup.step === 2
        Title { text: qsTr("How often?") }
        WhenForm { width: parent.width; app: setup.app; draft: setup.draft; onEdited: change => setup.change(change) }
    }
    Step {
        id: fourth
        visible: setup.step === 3
        Title { text: setup.existing ? qsTr("The password of these backups") : qsTr("The key to your backups") }
        Card {
            visible: setup.existing
            Words { text: qsTr("It is on the recovery sheet. From now on the wallet of this computer keeps it too.") }
            TextBox { id: typed; width: parent.width; fixed: true; secret: !look.active; room: 30; hint: qsTr("Password"); onAccepted: setup.next(); GlyphButton { id: look; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } glyph: "visibility"; label: qsTr("Show it"); onClicked: active = !active } }
        }
        Recovery { id: recovery; visible: !setup.existing; width: parent.width; app: setup.app; target: place.target ?? ({}); password: setup.password; onDone: setup.next() }
    }
    Item {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 44
        PillButton { anchors { left: parent.left; leftMargin: 4; verticalCenter: parent.verticalCenter } enabled: !setup.working; text: qsTr("Back"); onClicked: setup.back() }
        PillButton { anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter } primary: true; enabled: setup.may; text: setup.step < 3 ? qsTr("Next") : setup.working ? qsTr("One moment…") : qsTr("Make the first backup"); onClicked: setup.next() }
    }
    Keys.onEscapePressed: back()
}

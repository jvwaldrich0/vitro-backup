// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Where it goes. Nothing that is there now is replaced without being shown first, and then it is kept beside it.
Sheet {
    id: sheet
    required property var app
    readonly property var desk: app.desk
    property var snapshot: ({})
    property var entries: []
    property string way: "beside"
    property string folder
    property var compared: null // {changed, gone, fresh, there: how many}, summed up
    property bool looking: false
    property int turn: 0
    readonly property bool whole: entries.length === 1 && entries[0].type === "dir"
    readonly property bool other: desk.state.other === true
    readonly property string target: way === "folder" ? folder : way === "fill" && other ? desk.plan.home : "" // empty: each to its own place
    readonly property var places: open && (way !== "folder" || folder) ? [...new Set(entries.map(e => desk.into(e.path, way, target)))] : []
    readonly property bool may: way === "folder" ? folder !== "" : way === "replace" ? compared !== null && !looking : true
    glyph: "restore-page"
    cardWidth: 540
    title: entries.length === 1 ? qsTr("Restore “%1”").arg(entries[0].name) : qsTr("Restore %n thing(s)", "", entries.length)
    subtitle: qsTr("From the backup of %1").arg(desk.date(snapshot.time ?? 0))
    onDismissed: { turn++; app.rest(); }
    onAccepted: go()
    function begin(snapshot, entries) {
        sheet.snapshot = snapshot;
        sheet.entries = entries;
        folder = "";
        compared = null;
        looking = false;
        way = other && whole && snapshot.paths.includes(entries[0].path) ? "fill" : "beside";
        open = true;
    }
    function choose(name) {
        way = name;
        if (name === "folder") // again too: the one that was chosen may be the wrong one
            app.pickFolder(qsTr("Where shall it go?"), path => folder = path);
        if (name === "replace" && !compared)
            compare();
    }
    function compare() {
        const mine = ++turn, sum = { changed: [], gone: 0, fresh: [], freshCount: 0, changedCount: 0, there: 0, problem: "" };
        looking = true;
        const next = i => {
            if (mine !== turn)
                return;
            if (i === entries.length) {
                looking = false;
                compared = sum;
                return;
            }
            desk.ask("Compare", [other, snapshot.id, entries[i].path], answer => {
                if (answer.result !== "")
                    sum.problem = answer.result;
                else {
                    sum.changed.push(...answer.changed.names);
                    sum.changedCount += answer.changed.files;
                    sum.fresh.push(...answer.fresh.names);
                    sum.freshCount += answer.fresh.files;
                    sum.gone += answer.gone.files;
                    sum.there += answer.there ? 1 : 0;
                }
                next(i + 1);
            });
        };
        next(0);
    }
    function go() {
        if (!may)
            return;
        const wish = { snapshot: snapshot.id, time: snapshot.time, paths: entries.map(e => e.path), way: way };
        if (target)
            wish.folder = target;
        desk.ask("Restore", [other, wish], answer => { if (answer.result) app.toast(answer.result === "busy" ? qsTr("Something else is still running.") : desk.words(answer.result), "error"); });
        open = false;
        app.rest();
    }
    component Way: Rectangle {
        id: option
        property string name
        property string note
        property string value
        readonly property bool on: sheet.way === value
        width: parent.width
        height: words.height + 20
        radius: 12
        color: on ? Qt.alpha(Theme.accent, 0.14) : area.containsMouse ? Theme.hover : Theme.action
        border.width: activeFocus ? 2 : on ? 1 : 0
        border.color: Theme.accent
        activeFocusOnTab: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.description: note
        Accessible.checked: on
        Accessible.onPressAction: sheet.choose(value)
        Keys.onSpacePressed: sheet.choose(value)
        Rectangle { x: 14; anchors.verticalCenter: parent.verticalCenter; width: 16; height: 16; radius: 8; color: "transparent"; border.width: option.on ? 5 : 1.5; border.color: option.on ? Theme.accent : Theme.faint }
        Column {
            id: words
            x: 42
            width: parent.width - 54
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: option.name; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 13; weight: Font.Medium } }
            Words { font.pixelSize: 11; text: option.note }
        }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: sheet.choose(option.value) }
    }
    Way { value: "beside"; name: qsTr("Beside what is there"); note: qsTr("Nothing is replaced. When a name is taken, the one from the backup gets the date in its name.") }
    Way { value: "folder"; name: qsTr("In another folder…"); note: qsTr("Nothing is replaced there either.") }
    Way { visible: sheet.whole; value: "fill"; name: sheet.other ? qsTr("Into your home folder") : qsTr("Only what is missing"); note: sheet.other ? qsTr("Everything in it goes to its place. What is there already stays, and its version from the backup goes into a folder “Restored”.") : qsTr("What was deleted comes back to its place. What is there stays, and its version from the backup goes into a folder “Restored”.") }
    Way { visible: !sheet.other; value: "replace"; name: qsTr("In the place of what is there"); note: qsTr("What is there now is kept, with “replaced” and the time in its name.") }
    Column { // in full, before anything is written
        visible: sheet.places.length > 0
        width: parent.width
        spacing: 4
        Repeater { model: sheet.places.slice(0, 4); Words { required property string modelData; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; color: Theme.text; text: qsTr("Goes into %1").arg(modelData) } }
        Words { visible: sheet.places.length > 4; text: visible ? qsTr("And %n more.", "", sheet.places.length - 4) : "" }
    }
    Rectangle {
        visible: sheet.way === "replace"
        width: parent.width
        height: says.height + 24
        radius: 12
        color: Qt.alpha(Theme.warning, 0.12)
        border.color: Qt.alpha(Theme.warning, 0.35)
        Column {
            id: says
            x: 14
            y: 12
            width: parent.width - 28
            spacing: 6
            Text { width: parent.width; wrapMode: Text.Wrap; color: Theme.text; font.pixelSize: 12; text: sheet.looking || !sheet.compared ? qsTr("Comparing with what is there now…") : sheet.compared.problem ? sheet.desk.words(sheet.compared.problem) : sheet.compared.there === 0 ? qsTr("Nothing is there now, so nothing is replaced.") : sheet.compared.changedCount + sheet.compared.freshCount + sheet.compared.gone === 0 ? qsTr("What is there is the same as in the backup.") : [sheet.compared.changedCount ? qsTr("%n file(s) go back to an older state.", "", sheet.compared.changedCount) : "", sheet.compared.freshCount ? qsTr("%n file(s) aren't in the backup and will only be in the replaced folder.", "", sheet.compared.freshCount) : "", sheet.compared.gone ? qsTr("%n deleted file(s) come back.", "", sheet.compared.gone) : ""].filter(t => t).join(" ") }
            Repeater { model: sheet.compared ? [...sheet.compared.changed, ...sheet.compared.fresh].slice(0, 8) : []; Text { required property string modelData; width: says.width; elide: Text.ElideMiddle; text: modelData; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 11 } }
            Words { visible: text !== ""; text: { const n = sheet.compared ? sheet.compared.changedCount + sheet.compared.freshCount - Math.min(8, sheet.compared.changed.length + sheet.compared.fresh.length) : 0; return n > 0 ? qsTr("And %n more.", "", n) : ""; } font.pixelSize: 11 }
        }
    }
    buttons: [
        PillButton { primary: true; danger: sheet.way === "replace" && (sheet.compared?.there ?? 0) > 0; enabled: sheet.may; text: sheet.way === "replace" && (sheet.compared?.there ?? 0) > 0 ? qsTr("Replace") : qsTr("Restore"); onClicked: sheet.go() },
        PillButton { text: qsTr("Cancel"); onClicked: sheet.dismiss() }
    ]
}

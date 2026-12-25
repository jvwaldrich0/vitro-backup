// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The backups by their dates, the folders in each of them, and a search through all of them.
Item {
    id: page
    required property var app
    readonly property var desk: app.desk
    readonly property bool other: desk.state.other === true // of another computer or another plan
    property var snapshots: []
    property int at: -1 // which backup
    readonly property var snapshot: snapshots[at] ?? null
    property string path
    property var entries: []
    property var chosen: ({}) // packed path: entry
    readonly property int count: Object.keys(chosen).length
    property string problem
    property bool busy: false
    property int turn: 0
    property var hits: null // of the search
    property alias list: files
    function find() { finding.input.forceActiveFocus(); }
    readonly property bool narrow: width < 620
    readonly property var badges: ({ gone: [qsTr("deleted"), Theme.danger], changed: [qsTr("changed"), Theme.warning], same: ["", Theme.dim], there: ["", Theme.dim] })

    function load() {
        const mine = ++turn;
        busy = true;
        problem = "";
        desk.ask("Snapshots", [other], answer => {
            if (mine !== turn)
                return;
            busy = false;
            if (answer.result !== "")
                return void (problem = answer.result);
            snapshots = answer.snapshots;
            if (snapshots.length)
                pick(0);
        });
    }
    function root(s) { return s.paths.length === 1 ? s.paths[0] : s.paths.includes(desk.plan.home) ? desk.plan.home : ""; }
    function pick(i) {
        const same = snapshot && root(snapshots[i]) === root(snapshot) && path;
        at = i;
        hits = null;
        read(same ? path : root(snapshots[i]) || "/");
    }
    function read(folder) {
        const mine = ++turn;
        path = folder;
        chosen = {};
        busy = true;
        problem = "";
        hits = null;
        desk.ask("Browse", [other, snapshot.id, folder], answer => {
            if (mine !== turn)
                return;
            busy = false;
            problem = answer.result;
            const order = e => e.type === "dir" ? 0 : 1;
            entries = (answer.entries ?? []).sort((a, b) => order(a) - order(b) || a.name.localeCompare(b.name));
            files.currentIndex = entries.length ? 0 : -1;
            files.positionViewAtBeginning();
        });
    }
    function search(words) {
        if (words.trim().length < 2)
            return void (hits = null);
        const mine = ++turn;
        busy = true;
        problem = "";
        desk.ask("Search", [other, words], answer => {
            if (mine !== turn)
                return;
            busy = false;
            problem = answer.result;
            hits = answer.hits ?? [];
        });
    }
    function toggle(entry) {
        const all = Object.assign({}, chosen);
        all[entry.path] ? delete all[entry.path] : all[entry.path] = entry;
        chosen = all;
    }
    function enter(entry) { entry.type === "dir" ? read(entry.path) : toggle(entry); }
    function up() { if (path !== "/" && !snapshot?.paths.includes(path)) read(desk.above(path)); }
    function restore() { if (count) app.restore(snapshot, Object.values(chosen)); }
    function version(hit, one) { return snapshots.find(s => s.id === one.snapshot); }
    function versions(hit) { app.menu(hit.versions.filter(v => version(hit, v)).map(v => ({ name: desk.date(version(hit, v).time) + (hit.type === "dir" ? "" : "  ·  " + desk.size(v.size)), act: () => app.restore(version(hit, v), [hit]) })), -1); }
    Component.onCompleted: load()
    onOtherChanged: { path = ""; at = -1; load(); }
    onVisibleChanged: if (visible && !snapshots.length) load()
    Connections { target: page.desk; function onPlanChanged() { if (!page.other && page.visible && (page.desk.plan.snapshots ?? []).length !== page.snapshots.length) page.load(); } }

    Rectangle { // whose backups these are
        id: banner
        visible: page.other
        width: parent.width - 4
        height: visible ? 40 : 0
        radius: 12
        color: Qt.alpha(Theme.accent, 0.14)
        Text { x: 14; width: parent.width - 60; height: 40; verticalAlignment: Text.AlignVCenter; elide: Text.ElideMiddle; text: qsTr("Backups in %1").arg(page.desk.state.otherName ?? ""); textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 12 }
        GlyphButton { anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } glyph: "close"; label: qsTr("Close them"); onClicked: { page.desk.tell("Close"); if (!page.desk.state.made) page.app.go("welcome"); } }
    }
    ListView { // the dates
        id: dates
        visible: !page.narrow
        anchors { left: parent.left; top: banner.bottom; topMargin: page.other ? 8 : 0; bottom: parent.bottom }
        width: 178
        clip: true
        model: page.snapshots
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: true
        currentIndex: page.at
        Keys.onReturnPressed: page.pick(currentIndex)
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Backups")
        delegate: Rectangle {
            id: date
            required property var modelData
            required property int index
            readonly property bool on: page.at === index && !page.hits
            width: dates.width - 8
            height: 44
            radius: 10
            color: on ? Qt.alpha(Theme.accent, Theme.dark ? 0.26 : 0.18) : dateArea.containsMouse ? Theme.hover : "transparent"
            border.width: dates.activeFocus && ListView.isCurrentItem ? 2 : 0
            border.color: Theme.accent
            Accessible.role: Accessible.ListItem
            Accessible.name: when.text
            Accessible.onPressAction: page.pick(index)
            Text { id: when; x: 10; y: 6; width: parent.width - 20; elide: Text.ElideRight; text: page.desk.date(date.modelData.time); color: Theme.text; font.pixelSize: 12 }
            Text { x: 10; y: 23; width: parent.width - 20; elide: Text.ElideRight; textFormat: Text.PlainText; text: (page.other && date.modelData.host ? date.modelData.host + "  ·  " : "") + (date.modelData.bytes >= 0 ? page.desk.size(date.modelData.bytes) : "") + (date.modelData.ours && !date.modelData.complete ? "  ·  " + qsTr("incomplete") : ""); color: date.modelData.ours && !date.modelData.complete ? Theme.warning : Theme.dim; font.pixelSize: 11 }
            MouseArea { id: dateArea; anchors.fill: parent; hoverEnabled: true; onClicked: page.pick(date.index) }
        }
        Thumb { list: dates }
    }
    Item {
        anchors { left: page.narrow ? parent.left : dates.right; leftMargin: page.narrow ? 0 : 10; right: parent.right; top: banner.bottom; topMargin: page.other ? 8 : 0; bottom: parent.bottom }
        TextBox { id: finding; width: parent.width - 4; implicitHeight: 34; radius: 17; atRight: false; hint: qsTr("Find a file in all backups"); room: 30; enabled: page.snapshots.length > 0; Keys.onDownPressed: (page.hits ? found : files).forceActiveFocus(); onAccepted: page.search(text); onEdited: if (!text) page.hits = null; GlyphButton { anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter } glyph: finding.text && page.hits ? "close" : "search"; label: finding.text && page.hits ? qsTr("Back to the folders") : qsTr("Search"); onClicked: { if (page.hits) { finding.text = ""; page.hits = null; } else page.search(finding.text); } } }
        Row { // where it is
            id: crumbs
            y: 42
            width: parent.width
            height: 28
            visible: !page.hits && page.snapshot !== null
            spacing: 6
            Chip { visible: page.narrow; glyph: "history"; text: page.desk.date(page.snapshot?.time ?? 0); onClicked: page.app.menu(page.snapshots.map((s, i) => ({ name: page.desk.date(s.time), act: () => page.pick(i) })), page.at) }
            GlyphButton { enabled: page.path !== "/" && !page.snapshot?.paths.includes(page.path); opacity: enabled ? 1 : 0.35; glyph: "arrow-upward"; label: qsTr("The folder above"); onClicked: page.up() }
            Text { width: parent.width - x - 40; height: 28; verticalAlignment: Text.AlignVCenter; elide: Text.ElideMiddle; text: page.desk.name(page.path); textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 12 }
            GlyphButton { visible: (page.snapshot?.paths.length ?? 0) > 1; glyph: "folder-open"; label: qsTr("The other folders of this backup"); onClicked: page.app.menu(page.snapshot.paths.map(p => ({ name: page.desk.name(p), glyph: "folder", act: () => page.read(p) })), -1) }
        }
        ListView {
            id: files
            visible: !page.hits
            anchors { fill: parent; topMargin: 76; bottomMargin: bottom.height + 6 }
            clip: true
            model: page.entries
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            opacity: page.busy ? 0.5 : 1
            Keys.onReturnPressed: if (page.entries[currentIndex]) page.enter(page.entries[currentIndex])
            Keys.onSpacePressed: if (page.entries[currentIndex]) page.toggle(page.entries[currentIndex])
            Keys.onPressed: event => { if (event.key === Qt.Key_Backspace) { page.up(); event.accepted = true; } }
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Files")
            delegate: Rectangle {
                id: file
                required property var modelData
                required property int index
                readonly property bool on: page.chosen[modelData.path] !== undefined
                width: files.width - 8
                height: 36
                radius: 9
                color: on ? Qt.alpha(Theme.accent, 0.16) : fileArea.containsMouse ? Theme.hover : index % 2 ? "transparent" : Theme.row
                border.width: files.activeFocus && ListView.isCurrentItem ? 2 : 0
                border.color: Theme.accent
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.name
                Accessible.description: badge.text
                Accessible.onPressAction: page.enter(modelData)
                MouseArea { id: fileArea; anchors.fill: parent; hoverEnabled: true; onClicked: { files.currentIndex = file.index; page.toggle(file.modelData); } onDoubleClicked: if (file.modelData.type === "dir") page.read(file.modelData.path) }
                Tick { x: 8; anchors.verticalCenter: parent.verticalCenter; activeFocusOnTab: false; on: file.on; label: file.modelData.name; onToggled: page.toggle(file.modelData) }
                Glyph { x: 40; anchors.verticalCenter: parent.verticalCenter; size: 18; name: file.modelData.type === "dir" ? "folder" : file.modelData.type === "symlink" ? "link" : "description"; color: file.modelData.type === "dir" ? Theme.accent : Theme.dim }
                Text { x: 66; width: parent.width - x - right.width - 14; height: 36; verticalAlignment: Text.AlignVCenter; elide: Text.ElideMiddle; text: file.modelData.name + (file.modelData.to ? " → " + file.modelData.to : ""); textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 13 }
                Row {
                    id: right
                    anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
                    spacing: 10
                    Rectangle { visible: badge.text !== ""; anchors.verticalCenter: parent.verticalCenter; width: badge.width + 14; height: 18; radius: 9; color: Qt.alpha(badge.color, 0.16); Text { id: badge; anchors.centerIn: parent; text: page.badges[file.modelData.now]?.[0] ?? ""; color: page.badges[file.modelData.now]?.[1] ?? Theme.dim; font.pixelSize: 10 } }
                    Text { visible: !page.narrow && file.modelData.type !== "dir"; anchors.verticalCenter: parent.verticalCenter; text: page.desk.date(file.modelData.time, false); color: Theme.dim; font.pixelSize: 11 }
                    Text { visible: file.modelData.type === "file"; anchors.verticalCenter: parent.verticalCenter; width: 60; horizontalAlignment: Text.AlignRight; text: page.desk.size(file.modelData.size); color: Theme.dim; font { pixelSize: 11; features: ({ "tnum": 1 }) } }
                    GlyphButton { visible: file.modelData.type === "dir"; activeFocusOnTab: false; glyph: "chevron-right"; label: qsTr("Go into it"); onClicked: page.read(file.modelData.path) }
                }
            }
            Thumb { list: files }
        }
        ListView {
            id: found
            visible: !!page.hits
            anchors { fill: parent; topMargin: 44 }
            clip: true
            model: page.hits ?? []
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            Keys.onReturnPressed: if (page.hits[currentIndex]) page.versions(page.hits[currentIndex])
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Files")
            delegate: Rectangle {
                id: hit
                required property var modelData
                width: found.width - 8
                height: 48
                radius: 10
                color: Theme.row
                border.width: found.activeFocus && ListView.isCurrentItem ? 2 : 0
                border.color: Theme.accent
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.name
                Accessible.description: modelData.folder
                Accessible.onPressAction: page.versions(modelData)
                Glyph { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 18; name: hit.modelData.type === "dir" ? "folder" : "description"; color: hit.modelData.type === "dir" ? Theme.accent : Theme.dim }
                Column {
                    x: 40
                    width: parent.width - x - versions.width - 18
                    anchors.verticalCenter: parent.verticalCenter
                    Text { width: parent.width; elide: Text.ElideMiddle; text: hit.modelData.name; textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 13 }
                    Text { width: parent.width; elide: Text.ElideMiddle; text: hit.modelData.folder; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 11 }
                }
                Chip { id: versions; activeFocusOnTab: false; anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter } glyph: "history"; text: qsTr("in %n backup(s)", "", hit.modelData.versions.length); onClicked: page.versions(hit.modelData) }
            }
            Thumb { list: found }
        }
        Empty { shown: !page.busy && (!!page.problem || (page.hits ? page.hits.length === 0 : page.snapshots.length === 0 || page.entries.length === 0)); glyph: page.problem ? "error" : page.hits ? "search" : "folder-open"; text: page.problem ? page.desk.words(page.problem) : page.hits ? qsTr("Nothing with this name is in the backups.") : page.snapshots.length === 0 ? qsTr("There is no backup yet.") : qsTr("This folder is empty.") }
        Text { anchors { horizontalCenter: parent.horizontalCenter } y: parent.height / 2; visible: page.busy && !page.entries.length; text: qsTr("Looking…"); color: Theme.dim; font.pixelSize: 13 }
        Item {
            id: bottom
            visible: !page.hits && page.snapshot !== null
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: visible ? 38 : 0
            Text { anchors { left: parent.left; leftMargin: 6; verticalCenter: parent.verticalCenter } width: parent.width - buttons.width - 16; elide: Text.ElideRight; text: page.count ? qsTr("%n chosen", "", page.count) : qsTr("Choose what you want back"); color: Theme.dim; font.pixelSize: 12 }
            Row {
                id: buttons
                anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                spacing: 8
                PillButton { visible: !page.count; text: qsTr("All of this folder…"); onClicked: page.app.restore(page.snapshot, [{ path: page.path, name: page.desk.last(page.path), type: "dir" }]) }
                PillButton { primary: true; enabled: page.count > 0; glyph: "restore-page"; text: qsTr("Restore…"); onClicked: page.restore() }
            }
        }
    }
}

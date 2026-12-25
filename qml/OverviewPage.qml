// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// How things are, and what to do about it.
Page {
    id: page
    required property var app
    readonly property var desk: app.desk
    readonly property var state_: desk.state
    readonly property var last: state_.last ?? ({})
    readonly property string word: state_.problem?.word ?? ""
    readonly property bool working: !!state_.job?.kind
    readonly property bool fine: !word && !state_.late && !state_.shrunk && !state_.lost
    readonly property var snapshots: desk.plan.snapshots ?? []
    readonly property var phases: ({ looking: qsTr("Looking at the files"), copying: qsTr("Copying what is new"), finishing: qsTr("Looking for what changed meanwhile"), cleaning: qsTr("Taking old backups away"), checking: qsTr("Reading a part of the backups again"), repairing: qsTr("Repairing"), restoring: qsTr("Restoring"), placing: qsTr("Putting everything in its place") })
    function phase() { return phases[state_.job?.phase] ?? qsTr("Getting ready"); }
    function names(list) { return (list ?? []).map(n => ({ name: n })); }

    Rectangle { // the one thing that matters
        width: parent.width
        height: hero.height + 40
        radius: 20
        readonly property color tint: page.word || page.state_.lost ? Theme.danger : !page.fine ? Theme.warning : page.state_.good ? Theme.good : Theme.accent
        color: Qt.alpha(tint, Theme.dark ? 0.13 : 0.1)
        border.color: Qt.alpha(tint, 0.3)
        Column {
            id: hero
            x: 20
            y: 20
            width: parent.width - 40
            spacing: 14
            Row {
                width: parent.width
                spacing: 16
                Rectangle {
                    width: 54
                    height: 54
                    radius: 18
                    color: Qt.alpha(parent.parent.parent.tint, 0.22)
                    Glyph { anchors.centerIn: parent; size: 30; name: page.working ? "sync" : page.word || page.state_.lost ? "error" : !page.fine ? "warning" : page.state_.good ? "verified" : "shield"; color: parent.parent.parent.parent.tint; RotationAnimation on rotation { running: page.working && page.app.awake && Theme.pace > 0; loops: Animation.Infinite; from: 360; to: 0; duration: 2400; onStopped: parent.rotation = 0 } }
                }
                Column {
                    width: parent.width - 70
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 20; weight: Font.DemiBold } text: page.working ? ({ backup: qsTr("Backing up"), check: qsTr("Checking the backups"), repair: qsTr("Repairing the backups"), clean: qsTr("Taking old backups away"), restore: qsTr("Restoring"), unlock: qsTr("One moment…") })[page.state_.job.kind] : page.word ? (page.word === "partial" ? qsTr("The last backup is incomplete") : page.word === "damaged" ? qsTr("The backups are damaged") : qsTr("The last backup failed")) : page.state_.lost ? qsTr("Something was lost in the backups") : page.state_.shrunk ? qsTr("The last backup is much smaller") : page.state_.late ? qsTr("There is no recent backup") : page.state_.good ? qsTr("Your files are safe") : qsTr("No backup yet") }
                    Words { font.pixelSize: 13; text: page.working ? page.phase() + (page.state_.job.total ? "  ·  " + qsTr("%1 of %2").arg(page.desk.size(page.state_.job.bytes ?? 0)).arg(page.desk.size(page.state_.job.total)) : "") : page.word ? page.desk.words(page.word) : page.state_.lost ? qsTr("Some old versions were damaged and couldn't be made anew. What is on this computer now is stored completely.") : page.state_.shrunk ? qsTr("It has %1, the one before had %2. Were these files deleted on purpose? Until you say so, no old backup goes.").arg(page.desk.size(page.last.bytes ?? 0)).arg(page.desk.size(page.state_.goodBytes ?? 0)) : page.state_.good ? qsTr("The last complete backup was made %1.").arg(page.desk.ago(page.state_.good)) : qsTr("The first one takes the longest. After it only what changed is copied.") }
                    Words { visible: !page.working && !!page.word && !!page.state_.problem?.detail; text: page.state_.problem?.detail ?? ""; maximumLineCount: 3; elide: Text.ElideRight; font.pixelSize: 11 }
                }
            }
            Meter { visible: page.working && (page.state_.percent ?? -1) >= 0; width: parent.width; part: (page.state_.percent ?? 0) / 100 }
            Text { visible: page.working && page.state_.job?.phase === "copying" && text !== ""; width: parent.width; elide: Text.ElideMiddle; text: page.state_.job?.item ?? ""; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 11 }
            Flow {
                width: parent.width
                spacing: 8
                PillButton { visible: page.working; glyph: "stop-circle"; text: qsTr("Stop"); onClicked: page.desk.tell("Stop") }
                PillButton { visible: !page.working && page.fine; primary: true; glyph: "shield"; text: qsTr("Back up now"); onClicked: page.app.backup() }
                PillButton { visible: !page.working && !page.fine && !fix.visible; primary: true; glyph: "refresh"; text: qsTr("Try again now"); onClicked: page.app.backup() }
                PillButton { id: fix; visible: !page.working && text !== ""; primary: true; glyph: "build"; text: page.app.remedy(page.word)?.name ?? (page.state_.shrunk && !page.word ? qsTr("Yes, on purpose") : page.state_.lost && !page.word ? qsTr("I understand") : ""); onClicked: page.word ? page.app.remedy(page.word).act() : page.state_.shrunk ? page.desk.tell("Accept") : page.desk.tell("Backup") }
                PillButton { visible: !page.working && fix.visible; glyph: "refresh"; text: qsTr("Back up now"); onClicked: page.app.backup() }
            }
        }
    }
    Card { // each of the last days that has one
        visible: page.snapshots.length > 0
        title: qsTr("%n backup(s)", "", page.snapshots.length)
        Row {
            id: days
            width: parent.width
            spacing: 4
            readonly property int count: width > 480 ? 30 : 15
            readonly property var by: {
                const out = {};
                for (const s of page.snapshots) {
                    const day = new Date(s.time).setHours(0, 0, 0, 0);
                    const one = out[day] ?? (out[day] = { count: 0, whole: false, added: 0 });
                    one.count++;
                    one.whole = one.whole || s.complete;
                    one.added += Math.max(0, s.added);
                }
                return out;
            }
            readonly property real most: Math.max(1, ...Object.values(by).map(d => d.added))
            Repeater {
                model: days.count
                Item {
                    id: day
                    required property int index
                    readonly property var date: { const d = new Date(); d.setHours(0, 0, 0, 0); d.setDate(d.getDate() - (days.count - 1 - index)); return d; }
                    readonly property var one: days.by[date.getTime()]
                    width: (days.width - (days.count - 1) * 4) / days.count
                    height: 52
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; radius: 3; height: day.one ? 10 + 42 * Math.sqrt(day.one.added / days.most) : 5; color: !day.one ? Theme.track : day.one.whole ? Theme.accent : Theme.warning }
                    HoverHandler { id: over }
                    Tip { shown: over.hovered; above: true; text: page.desk.date(day.date.getTime(), false) + (day.one ? ": " + qsTr("%n backup(s)", "", day.one.count) + ", +" + page.desk.size(day.one.added) : "") }
                }
            }
        }
        Item {
            width: parent.width
            height: 30
            Words { anchors.verticalCenter: parent.verticalCenter; width: parent.width - browse.width - 12; text: qsTr("The oldest is of %1.").arg(page.desk.date(page.snapshots[page.snapshots.length - 1]?.time ?? 0, false)) }
            PillButton { id: browse; anchors.right: parent.right; glyph: "history"; text: qsTr("Look inside"); onClicked: page.app.go("restore") }
        }
    }
    Grid {
        width: parent.width
        columns: width > 560 ? 2 : 1
        spacing: 12
        readonly property real one: (width - (columns - 1) * 12) / columns
        Card {
            width: parent.one
            title: qsTr("The last one")
            visible: !!page.last.at
            Line { text: page.desk.date(page.last.at ?? 0); note: qsTr("%1 in %n file(s)", "", page.last.files ?? 0).arg(page.desk.size(page.last.bytes ?? 0)) }
            Line { text: qsTr("%1 were new").arg(page.desk.size(page.last.added ?? 0)); note: qsTr("so much room it took") }
            Line { visible: (page.last.unreadableCount ?? 0) > 0; tint: Theme.danger; text: qsTr("%n file(s) couldn't be read", "", page.last.unreadableCount ?? 0); Chip { text: qsTr("Which ones"); onClicked: page.app.unreadable() } }
            Line { visible: (page.last.changedCount ?? 0) > 0; text: qsTr("%n file(s) changed meanwhile", "", page.last.changedCount ?? 0); note: qsTr("their copy can be half old and half new"); Chip { text: qsTr("Which ones"); onClicked: page.app.list(qsTr("Changed during the backup"), qsTr("The next backup has them as they are then."), page.names(page.last.changed), { count: page.last.changedCount }) } }
            Line { visible: (page.last.busy ?? []).length > 0; text: qsTr("%n database(s) were in use", "", (page.last.busy ?? []).length); Chip { text: qsTr("Which ones"); onClicked: page.app.list(qsTr("Databases in use"), qsTr("Their copy may not open when a program wrote to them just then."), page.last.busy.map(b => ({ name: b.name, note: b.program }))) } }
        }
        Card {
            width: parent.one
            title: qsTr("What comes next")
            Line { text: page.state_.waits ? page.desk.words(page.state_.waits) : page.state_.next ? (page.state_.next <= Date.now() ? qsTr("The next one starts soon") : qsTr("The next one: %1").arg(page.desk.date(page.state_.next))) : qsTr("Only when you ask"); note: qsTr("to %1").arg(page.state_.target ?? "") }
            Line { text: page.state_.checkedAt ? qsTr("Checked %1").arg(page.desk.ago(page.state_.checkedAt)) : qsTr("Not checked yet"); note: qsTr("each week a part of the data is read again") }
            Line { text: page.state_.triedAt ? qsTr("Something was restored %1").arg(page.desk.ago(page.state_.triedAt)) : qsTr("Nothing was ever restored"); tint: page.state_.triedAt || !page.state_.good ? Theme.text : Theme.warning; note: page.state_.triedAt ? "" : qsTr("only that shows that a backup is good. Try it with one file: nothing is replaced."); Chip { visible: !page.state_.triedAt && !!page.state_.good; text: qsTr("Try it"); onClicked: page.app.go("restore") } }
        }
    }
}

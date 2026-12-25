// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// What is kept, with its sizes, and what isn't and why. The folders are counted anew after each change.
Column {
    id: form
    required property var app
    required property var draft // the plan that is being made
    signal edited(var change) // {name: value}
    property var survey: ({})
    property bool counting: false
    property int turn: 0
    readonly property var tops: (survey.tops ?? []).filter(t => draft.sources.some(s => t.path === s || t.path.startsWith(s + "/"))) // without the ones of the system
    readonly property var reasons: ({ cache: qsTr("a cache, programs make it again"), trash: qsTr("the trash"), flatpak: qsTr("programs from Flathub, they can be downloaded again"), machine: qsTr("a disk of a virtual machine"), backup: qsTr("it holds backups"), mount: qsTr("another disk or a network folder"), chosen: qsTr("you left it out"), root: qsTr("only the administrator may read it"), link: qsTr("only the link is kept, not what is behind it") })
    spacing: 12
    function count() {
        const mine = ++turn;
        counting = true;
        app.desk.ask("Survey", [draft], answer => {
            if (mine !== turn)
                return;
            counting = false;
            if (answer.result === "")
                survey = answer;
            else
                app.toast(app.desk.words(answer.result), "error");
        });
    }
    function set(name, value) { edited({ [name]: value }); wait.restart(); }
    function without(list, path) { return list.filter(p => p !== path); }
    function bytes(why) { const one = survey.whys?.[why]; return one ? app.desk.size(one.bytes) : ""; }
    function all() {
        app.list(qsTr("What isn't kept"), "", survey.left.map(l => ({ name: l.name, note: reasons[l.why] ?? l.why, at: l.bytes >= 0 ? app.desk.size(l.bytes) : "" })), { count: survey.leftCount });
    }
    Component.onCompleted: count()
    Timer { id: wait; interval: 350; onTriggered: form.count() }

    Card {
        title: qsTr("Folders")
        Repeater {
            model: form.draft.sources
            Line {
                required property string modelData
                text: form.app.desk.name(modelData)
                note: modelData === form.app.desk.plan.home ? qsTr("Your home folder") : ""
                GlyphButton { visible: form.draft.sources.length > 1; glyph: "close"; label: qsTr("Don't keep this folder"); onClicked: form.set("sources", form.without(form.draft.sources, parent.parent.modelData)) }
            }
        }
        Row {
            spacing: 8
            PillButton { glyph: "add"; text: qsTr("Another folder…"); onClicked: form.app.pickFolder(qsTr("A folder that shall be kept"), path => { if (!form.draft.sources.includes(path)) form.set("sources", [...form.draft.sources, path]); }) }
        }
    }
    Card {
        id: sizes
        title: form.survey.bytes === undefined ? qsTr("Counting…") : qsTr("%1 in %n file(s)", "", form.survey.files).arg(form.app.desk.size(form.survey.bytes))
        Behavior on opacity { NumberAnimation { duration: Theme.calm } }
        opacity: form.counting && form.survey.bytes !== undefined ? 0.6 : 1
        Repeater {
            model: form.tops.slice(0, more.on ? 200 : 7)
            Item {
                id: top
                required property var modelData
                width: parent.width
                height: 26
                readonly property bool chosen: form.draft.excluded.includes(modelData.path)
                readonly property bool out: modelData.left && !chosen
                Tick { id: tick; y: 3; enabled: !top.out; on: !top.modelData.left; label: form.app.desk.last(top.modelData.path); onToggled: on => form.set("excluded", on ? form.without(form.draft.excluded, top.modelData.path) : [...form.draft.excluded, top.modelData.path]) }
                Glyph { x: 30; y: 5; size: 16; name: top.modelData.folder ? "folder" : "description"; color: Theme.dim }
                Text { x: 54; width: parent.width * 0.5 - 60; height: 26; verticalAlignment: Text.AlignVCenter; elide: Text.ElideMiddle; text: form.app.desk.last(top.modelData.path); textFormat: Text.PlainText; color: top.modelData.left ? Theme.dim : Theme.text; font { pixelSize: 13; strikeout: top.modelData.left } }
                Meter { visible: !top.modelData.left; x: parent.width * 0.5; y: 11; width: parent.width * 0.5 - 90; height: 4; part: top.modelData.bytes / Math.max(1, form.survey.bytes) }
                Text { anchors.right: parent.right; height: 26; verticalAlignment: Text.AlignVCenter; text: form.app.desk.size(top.modelData.bytes); color: Theme.dim; font { pixelSize: 12; features: ({ "tnum": 1 }) } }
            }
        }
        PillButton { id: more; property bool on: false; visible: form.tops.length > 7; text: on ? qsTr("Fewer") : qsTr("All %n", "", form.tops.length); onClicked: on = !on }
    }
    Card {
        title: qsTr("Left out")
        Line { text: qsTr("Caches"); note: qsTr("Programs make them again"); Words { width: implicitWidth; text: form.bytes("cache") } Toggle { label: qsTr("Leave out caches"); on: form.draft.caches; onToggled: on => form.set("caches", on) } }
        Line { text: qsTr("The trash"); Words { width: implicitWidth; text: form.bytes("trash") } Toggle { label: qsTr("Leave out the trash"); on: form.draft.trash; onToggled: on => form.set("trash", on) } }
        Line { text: qsTr("Programs from Flathub"); note: qsTr("They can be downloaded again. Their settings and documents are kept."); Words { width: implicitWidth; text: form.bytes("flatpak") } Toggle { label: qsTr("Leave out programs from Flathub"); on: form.draft.flatpaks; onToggled: on => form.set("flatpaks", on) } }
        Line { text: qsTr("Disks of virtual machines"); note: qsTr("They are big, and change completely each time that they run"); Words { width: implicitWidth; text: form.bytes("machine") || (form.survey.machines ? form.app.desk.size(form.survey.machines) : "") } Toggle { label: qsTr("Leave out disks of virtual machines"); on: form.draft.machines; onToggled: on => form.set("machines", on) } }
        Words { text: qsTr("Other backups, other disks and network folders inside of these folders are never kept.") }
        PillButton { visible: (form.survey.leftCount ?? 0) > 0; glyph: "visibility"; text: qsTr("Show all %n", "", form.survey.leftCount ?? 0); onClicked: form.all() }
    }
    Card {
        title: qsTr("The system")
        Line { text: qsTr("Settings of the system and lists of what is installed"); note: qsTr("What you may read in /etc, and the names of the packages, Flatpak programs and services. Nothing of it is restored by itself."); Toggle { label: qsTr("Keep the settings of the system"); on: form.draft.system; onToggled: on => form.set("system", on) } }
    }
    Card {
        visible: (form.survey.unreadableCount ?? 0) > 0
        tint: Qt.alpha(Theme.warning, 0.5)
        title: qsTr("%n of these can't be read", "", form.survey.unreadableCount ?? 0)
        Words { text: qsTr("With them no backup is complete. Leave them out, or ask the administrator for the right to read them.") }
        Row {
            spacing: 8
            PillButton { glyph: "visibility"; text: qsTr("Show them"); onClicked: form.app.list(qsTr("What can't be read"), "", form.survey.unreadable, { count: form.survey.unreadableCount, glyph: "lock" }) }
            PillButton { text: qsTr("Leave them out"); onClicked: form.set("excluded", [...form.draft.excluded, ...form.survey.unreadable.map(u => u.path)]) }
        }
    }
    Card {
        visible: (form.survey.busy ?? []).length > 0
        title: qsTr("Databases in use")
        Words { text: qsTr("A program that writes to its database during the backup can leave a copy there that doesn't open. This disk can't hold everything still for a moment, so each backup says which files changed meanwhile. Close these programs now and then when a backup runs: %1").arg([...new Set((form.survey.busy ?? []).map(b => b.program))].slice(0, 12).join(", ")) }
    }
}

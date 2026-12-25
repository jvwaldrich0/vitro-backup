// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// How often, and how long the backups stay.
Column {
    id: form
    required property var app
    required property var draft
    signal edited(var change)
    spacing: 12
    function keep(name, text) { form.edited({ keep: Object.assign({}, form.draft.keep, { [name]: Math.max(name === "daily" ? 1 : 0, Math.min(1000, parseInt(text) || 0)) }) }); }
    Card {
        title: qsTr("When")
        Flow {
            width: parent.width
            spacing: 8
            Repeater {
                model: [{ hours: 1, name: qsTr("Every hour") }, { hours: 24, name: qsTr("Every day") }, { hours: 168, name: qsTr("Every week") }, { hours: 0, name: qsTr("Only when I ask") }]
                Chip { required property var modelData; implicitHeight: 32; radius: 16; tint: Theme.accent; glyph: set ? "check" : ""; text: modelData.name; set: form.draft.hours === modelData.hours; onClicked: form.edited({ hours: modelData.hours }) }
            }
        }
        Words { text: form.draft.hours ? qsTr("Also with this window closed. It waits for the disk with the backups and for the power cable, and makes up for the time that the computer was off.") : qsTr("Nothing happens by itself, and nobody reminds you.") }
    }
    Card {
        title: qsTr("How long")
        Line { text: qsTr("Old backups go by themselves"); note: qsTr("Never the last good one, and none while something is wrong with them"); Toggle { label: qsTr("Old backups go by themselves"); on: form.draft.clean; onToggled: on => form.edited({ clean: on }) } }
        Grid {
            width: parent.width
            visible: form.draft.clean
            columns: width > 480 ? 4 : 2
            spacing: 8
            Repeater {
                model: [{ name: "daily", label: qsTr("Days") }, { name: "weekly", label: qsTr("Weeks") }, { name: "monthly", label: qsTr("Months") }, { name: "yearly", label: qsTr("Years") }]
                TextBox { required property var modelData; width: (parent.width - (parent.columns - 1) * 8) / parent.columns; numeric: true; label: modelData.label; text: form.draft.keep[modelData.name]; onEdited: form.keep(modelData.name, text) }
            }
        }
        Words { visible: form.draft.clean; text: qsTr("One backup stays for each of the last %1 days, %2 weeks, %3 months and %4 years that have one.").arg(form.draft.keep.daily).arg(form.draft.keep.weekly).arg(form.draft.keep.monthly).arg(form.draft.keep.yearly) }
    }
}

// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Where the backups are or shall be: a disk, a folder, or another computer.
Column {
    id: form
    required property var app
    property var sources: []
    property bool existing: false // it looks for backups that are there
    property var target: null // the one that was chosen
    property var found: null // what the service says of it
    property bool looking: false
    property bool far: false // the boxes for another computer
    property int turn: 0
    readonly property bool good: !looking && found !== null && found.result === "" && (!existing || found.exists)
    spacing: 12
    function probe(target) {
        const mine = ++turn;
        form.target = target;
        found = null;
        looking = true;
        app.desk.askWith("Probe", [{ target: target, sources: sources }], "", answer => {
            if (mine !== turn)
                return;
            looking = false;
            found = answer;
            if (answer.target)
                form.target = answer.target;
            if (answer.result === "hostKey")
                scan(target);
        });
    }
    function scan(target) {
        const mine = turn;
        looking = true;
        app.desk.ask("Scan", [target], answer => {
            if (mine !== turn)
                return;
            looking = false;
            if (answer.problem || !answer.fingerprint)
                return void (found = { result: answer.problem === "name" ? "folder" : "network" });
            app.ask(qsTr("Is this the right computer?"), qsTr("It is the first time that %1 is asked. Compare this with what its owner says, or with what it shows itself:\n\n%2").arg(target.host).arg(answer.fingerprint), [{ name: qsTr("Yes, it is"), note: qsTr("From now on only a computer with this key is accepted"), glyph: "check", act: () => app.desk.ask("Trust", [answer.fingerprint], () => probe(target)) }], "lock");
        });
    }
    function folder(path) { far = false; probe({ kind: "folder", path: path }); }
    function sftp() { probe({ kind: "sftp", host: host.text.trim(), user: user.text.trim(), port: parseInt(port.text) || 0, path: app.desk.typed(path.text) }); }

    component Choice: Rectangle {
        id: choice
        property string glyph
        property string name
        property string note
        property bool on: false
        signal clicked
        width: form.width
        height: 56
        radius: 14
        opacity: enabled ? 1 : 0.5
        color: on ? Qt.alpha(Theme.accent, Theme.dark ? 0.22 : 0.14) : area.containsMouse ? Theme.hover : Theme.card
        border.width: activeFocus ? 2 : 1
        border.color: activeFocus || on ? Theme.accent : Theme.edge
        activeFocusOnTab: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.description: note
        Accessible.checked: on
        Accessible.onPressAction: clicked()
        Keys.onSpacePressed: clicked()
        Keys.onReturnPressed: clicked()
        Glyph { x: 16; anchors.verticalCenter: parent.verticalCenter; size: 22; name: choice.glyph; color: choice.on ? Theme.accent : Theme.dim }
        Column {
            x: 52
            width: parent.width - 66
            anchors.verticalCenter: parent.verticalCenter
            Text { width: parent.width; elide: Text.ElideMiddle; text: choice.name; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 13; weight: Font.Medium } }
            Text { visible: text !== ""; width: parent.width; elide: Text.ElideRight; text: choice.note; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 11 }
        }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: choice.clicked() }
    }
    Repeater {
        model: form.app.desk.plan.disks ?? []
        Choice {
            required property var modelData
            glyph: modelData.same ? "hard-drive" : "usb"
            name: modelData.name
            note: modelData.writable || form.existing ? qsTr("%1 free of %2").arg(form.app.desk.size(modelData.free)).arg(form.app.desk.size(modelData.size)) : qsTr("You may not write there. Choose a folder on it that is yours.")
            enabled: modelData.writable || form.existing
            on: form.target !== null && form.picked === modelData.path
            onClicked: { form.picked = modelData.path; form.folder(modelData.path); }
        }
    }
    property string picked // what was clicked, as the target can become a folder in it
    Choice { glyph: "folder-open"; name: form.picked === "folder" && form.target ? form.app.desk.name(form.path) : qsTr("A folder…"); note: qsTr("On this computer, on a disk, or on the network when it is mounted"); on: form.picked === "folder" && form.target !== null; onClicked: form.app.pickFolder(form.existing ? qsTr("The folder with the backups") : qsTr("The folder for the backups"), path => { form.picked = "folder"; form.path = path; form.folder(path); }) }
    property string path
    Choice { glyph: "dns"; name: qsTr("Another computer"); note: qsTr("By SFTP, with an SSH key that needs no password. For instance a NAS or a server."); on: form.far; onClicked: { form.picked = ""; form.target = null; form.found = null; form.far = true; host.input.forceActiveFocus(); } }
    Card {
        visible: form.far
        Grid {
            width: parent.width
            columns: width > 460 ? 2 : 1
            spacing: 8
            readonly property real one: (width - (columns - 1) * 8) / columns
            TextBox { id: host; width: parent.one; label: qsTr("Computer"); hint: "nas.local"; onAccepted: form.sftp() }
            TextBox { id: user; width: parent.one; label: qsTr("User"); hint: qsTr("as here"); onAccepted: form.sftp() }
            TextBox { id: path; width: parent.one; label: qsTr("Folder"); hint: "/backup/laptop"; onAccepted: form.sftp() }
            TextBox { id: port; width: parent.one; numeric: true; label: qsTr("Port"); hint: "22"; onAccepted: form.sftp() }
        }
        PillButton { enabled: host.text.trim() !== "" && path.text.trim().startsWith("/") && !form.looking; text: qsTr("Try it"); onClicked: form.sftp() }
    }
    Card {
        id: says
        visible: form.looking || form.found !== null
        readonly property bool bad: !form.looking && !form.good
        tint: bad ? Qt.alpha(Theme.danger, 0.5) : Theme.edge
        Row {
            width: parent.width
            spacing: 10
            Glyph { id: sign; size: 20; name: form.looking ? "refresh" : says.bad ? "error" : "check-circle"; color: form.looking ? Theme.dim : says.bad ? Theme.danger : Theme.good }
            Column {
                width: parent.width - 30
                spacing: 6
                Text { width: parent.width; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 13; text: form.looking ? qsTr("Looking…") : form.found?.result ? form.app.desk.words(form.found.result) : form.existing && !form.found?.exists ? qsTr("There are no backups there.") : form.found?.exists ? (form.existing ? qsTr("There are backups there.") : qsTr("There are backups there already. With their password they go on, and nothing of them is lost.")) : qsTr("The backups go to %1").arg(form.found?.place ?? "") }
                Words { visible: !!form.found?.exists; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; text: form.found?.place ?? "" }
                Words { visible: !!form.found?.detail; text: form.found?.detail ?? "" }
                Words { visible: form.good && (form.found?.free ?? 0) > 0 && !form.existing; text: qsTr("%1 are free.").arg(form.app.desk.size(form.found?.free ?? 0)) }
                Words { visible: form.good && !form.existing && !!form.found?.same; color: Theme.warning; text: qsTr("This is the same disk as the one with your files. When it breaks or is stolen, the backups are gone with it. It only helps against files that are deleted by mistake.") }
            }
        }
    }
}

// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Dialogs
import QtQuick.Window

Window {
    id: window
    required property var desk // Desk
    property string page: "" // "welcome", "setup", "overview", "restore", "settings"
    readonly property bool made: desk.state.made === true
    readonly property var pages: ({ welcome: qsTr("Welcome"), setup: qsTr("Set up backups"), overview: qsTr("Overview"), restore: qsTr("Restore"), settings: qsTr("Settings") })
    readonly property bool awake: visibility !== Window.Minimized && visibility !== Window.Hidden
    readonly property bool filled: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property bool compact: width < 760 // the side comes over it
    readonly property int sideWidth: compact ? 0 : 200
    readonly property bool sheetOpen: [question, picker, drawer, lister, wishes, outcome, opener, word, recovery].some(s => s.open)

    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    title: (pages[page] ?? "") + " — Vitro Backup"
    width: 980
    height: 720
    minimumWidth: 340
    minimumHeight: 480
    visible: true
    onActiveChanged: if (active) desk.refresh() // disks come and go

    function come(wanted) {
        visibility === Window.Minimized ? showNormal() : show();
        raise();
        requestActivate();
        if (wanted === "restore" ? made : pages[wanted] !== undefined)
            go(wanted);
        else if (wanted === "restore")
            openOther();
    }
    function go(where) { drawer.open = false; page = where; Qt.callLater(rest); }
    function rest() { (page === "restore" ? restoring.item?.list : views.current)?.forceActiveFocus(); }
    function toast(text, glyph, action, run) { note.show(text, glyph, action, run); }
    function menu(all, current, at) { picker.show(all, current, i => all[i].act(), at); }
    function ask(title, text, answers, glyph) { question.ask(title, text, answers, glyph); }
    function list(title, text, rows, options) { lister.list(title, text, rows, options); }
    function pickFolder(title, done) { folders.active = false; folders.active = true; folders.item.title = title; folders.item.done = done; folders.item.open(); }
    function saveFile(name, done) { saver.active = false; saver.active = true; saver.item.done = done; saver.item.selectedFile = saver.item.currentFolder + "/" + encodeURIComponent(name); saver.item.open(); }
    function openOther() { drawer.open = false; opener.open = true; }
    function backup() { desk.tell("Backup"); }
    function restore(snapshot, entries) {
        if (desk.state.job?.kind)
            return toast(qsTr("Something else is still running."), "hourglass-empty");
        if (entries.some(e => e.path === "/"))
            return toast(qsTr("Choose a folder in it."), "folder-open");
        wishes.begin(snapshot, entries);
    }
    function repair() {
        ask(qsTr("Repair the backups?"), qsTr("All of them are read, which takes a while. What is damaged and still on this computer is stored again. Old versions of files that are damaged and exist nowhere else are gone, and are taken out of the list."), [{ name: qsTr("Repair"), glyph: "build", act: () => { desk.tell("Repair"); go("overview"); } }], "build");
    }
    function typePassword() { word.open = true; }
    function showSheet() {
        desk.password((password, problem) => {
            if (!password)
                return toast(desk.words(problem), "error");
            recovery.password = password;
            recovery.open = true;
        });
    }
    function unreadable() {
        const last = desk.state.last;
        list(qsTr("What can't be read"), qsTr("Only a backup with everything in it is a complete one. Leave these out, or ask the administrator for the right to read them."), last.unreadable.map(n => ({ name: n })), { count: last.unreadableCount, glyph: "lock" });
    }
    // what can be done about a problem of the service
    function remedy(word_) {
        return ({
            partial: { name: qsTr("Which files?"), act: unreadable },
            password: { name: qsTr("Type the password…"), act: typePassword },
            noPassword: { name: qsTr("Type the password…"), act: typePassword },
            damaged: { name: qsTr("Repair…"), act: repair },
            engine: { name: qsTr("Copy the command"), act: () => { desk.copy("sudo pacman -S restic"); toast(qsTr("The command was copied"), "content-copy"); } },
            locked: { name: qsTr("Nobody is at work there…"), act: () => ask(qsTr("Is nobody at work there?"), qsTr("Another computer holds a lock on the backups:\n%1\n\nIt is probably left of a crash. When that computer is making a backup right now, though, both could damage each other.").arg(desk.state.problem?.detail ?? ""), [{ name: qsTr("Nobody is. Take the lock away"), glyph: "lock", danger: true, act: () => desk.tell("Unlock") }], "lock") },
            hostKey: { name: qsTr("Look at its key…"), act: () => desk.ask("Scan", [desk.plan.target], answer => answer.fingerprint ? ask(qsTr("Is this the right computer?"), qsTr("Its key isn't the one that was accepted. When nobody set it up anew, somebody else may be answering:\n\n%1").arg(answer.fingerprint), [{ name: qsTr("Yes, it is"), glyph: "check", danger: true, act: () => desk.ask("Trust", [answer.fingerprint], () => backup()) }], "warning") : toast(desk.words("network"), "error")) }
        })[word_];
    }
    Loader {
        id: folders
        active: false
        sourceComponent: FolderDialog { property var done; onAccepted: done(window.desk.pack(selectedFolder)) }
    }
    Loader {
        id: saver
        active: false
        sourceComponent: FileDialog { property var done; title: qsTr("Save the recovery sheet"); fileMode: FileDialog.SaveFile; defaultSuffix: "pdf"; nameFilters: ["PDF (*.pdf)"]; onAccepted: done(selectedFile) }
    }

    Component.onCompleted: { Theme.pace = desk.pace; start(); }
    function start() { if (desk.ready && (!page || (page === "overview" || page === "settings") && !made || page === "welcome" && made)) go(made ? "overview" : "welcome"); }
    Connections { target: window.desk; function onStateChanged() { window.start(); } }
    Frame { id: frame; window: window; radius: 12 }

    component Key: Shortcut { enabled: !window.sheetOpen }
    Shortcut { sequences: [StandardKey.Quit, StandardKey.Close]; onActivated: window.close() }
    Key { sequence: "Ctrl+1"; onActivated: window.go(window.made ? "overview" : "welcome") }
    Key { sequence: "Ctrl+2"; onActivated: window.made || window.desk.state.other ? window.go("restore") : window.openOther() }
    Key { sequence: "Ctrl+,"; onActivated: if (window.made) window.go("settings") }
    Key { sequences: [StandardKey.Find]; onActivated: if (window.page === "restore") restoring.item.find() }
    Key { sequence: "Ctrl+B"; onActivated: if (window.made) window.backup() }

    Rectangle {
        anchors.fill: parent
        radius: window.filled ? 0 : 12
        color: Theme.glass(frame.blur)
        border.width: window.filled ? 0 : 1
        border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.1)
    }
    Rectangle {
        visible: !window.compact
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: window.filled ? 0 : 1 }
        width: window.sideWidth - 1
        topLeftRadius: window.filled ? 0 : 11
        bottomLeftRadius: topLeftRadius
        color: Theme.side()
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }
    }
    MouseArea { // any empty spot moves the window
        anchors.fill: parent
        property point from
        onPressed: mouse => { from = Qt.point(mouse.x, mouse.y); window.rest(); }
        onPositionChanged: mouse => {
            if (pressed && Math.hypot(mouse.x - from.x, mouse.y - from.y) > 5)
                window.startSystemMove();
        }
        onDoubleClicked: mouse => {
            if (mouse.y < 48)
                window.filled ? window.showNormal() : window.showMaximized();
        }
    }
    Loader { // beside
        id: beside
        active: !window.compact
        enabled: !window.sheetOpen // or Tab would leave the sheet
        anchors { left: parent.left; leftMargin: 10; top: parent.top; topMargin: 50; bottom: parent.bottom; bottomMargin: 12 }
        width: window.sideWidth - 20
        sourceComponent: Side { app: window }
    }

    Item {
        id: main
        enabled: !window.sheetOpen
        anchors { fill: parent; leftMargin: window.sideWidth + (window.compact ? 10 : 14); rightMargin: window.compact ? 10 : 12; topMargin: 12; bottomMargin: 10 }
        Text { x: window.compact ? 78 : 4; width: tools.x - x - 8; height: 30; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight; text: window.pages[window.page] ?? ""; color: Theme.text; font { pixelSize: window.compact ? 14 : 16; weight: Font.DemiBold } }
        Row {
            id: tools
            anchors.right: parent.right
            y: 1
            spacing: 2
            GlyphButton { visible: window.compact && (window.made || window.desk.state.other === true); glyph: "shield"; label: qsTr("Pages"); onClicked: drawer.open = true }
        }
        Item {
            id: views
            readonly property Item current: window.page === "restore" ? restoring.item : window.page === "setup" ? setting.item : window.page === "settings" ? preferences.item : window.page === "overview" ? overview : welcome
            anchors { fill: parent; topMargin: 42 }
            Column { // the service doesn't answer
                visible: !window.desk.ready && window.desk.trouble !== ""
                anchors.centerIn: parent
                width: Math.min(420, parent.width)
                spacing: 12
                Glyph { anchors.horizontalCenter: parent.horizontalCenter; size: 42; name: "error"; color: Theme.faint }
                Words { horizontalAlignment: Text.AlignHCenter; text: qsTr("The service that makes the backups doesn't start.") + "\n" + window.desk.trouble }
            }
            WelcomePage { id: welcome; app: window; anchors.fill: parent; visible: window.page === "welcome" }
            OverviewPage { id: overview; app: window; anchors.fill: parent; visible: window.page === "overview" }
            Loader { id: setting; anchors.fill: parent; active: window.page === "setup"; sourceComponent: SetupPage { app: window } }
            Loader { id: restoring; anchors.fill: parent; active: window.page === "restore" || item; visible: window.page === "restore"; sourceComponent: RestorePage { app: window } }
            Loader { id: preferences; anchors.fill: parent; active: window.page === "settings"; sourceComponent: SettingsPage { app: window } }
        }
    }
    WindowButtons { x: 18; y: 17.5; window: window }

    Item { // the side over a narrow window
        id: drawer
        property bool open: false
        property real shown: open ? 1 : 0
        Behavior on shown { NumberAnimation { duration: Theme.calm; easing.type: Easing.OutCubic } }
        anchors.fill: parent
        visible: shown > 0
        z: 5
        onOpenChanged: open ? Qt.callLater(() => over.item?.forceActiveFocus()) : window.rest()
        Keys.onEscapePressed: open = false
        Connections { target: window; function onCompactChanged() { drawer.open = false; } }
        MouseArea { anchors.fill: parent; hoverEnabled: true; onClicked: drawer.open = false; onWheel: {} }
        Rectangle { anchors.fill: parent; radius: window.filled ? 0 : 12; color: Theme.dark ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(0, 0, 0, 0.24); opacity: drawer.shown }
        Rectangle {
            x: parent.width - width * drawer.shown - 8
            y: 8
            width: 240
            height: parent.height - 16
            radius: 16
            opacity: drawer.shown
            color: Theme.sheet
            border.color: Theme.line
            MouseArea { anchors.fill: parent }
            Loader { id: over; active: drawer.visible; anchors { fill: parent; margins: 12 } sourceComponent: Side { app: window } }
        }
    }
    Toast { id: note; z: 60; lift: 24 }
    ListSheet { id: lister; app: window }
    RestoreSheet { id: wishes; app: window; z: 10 }
    OutcomeSheet { id: outcome; app: window; z: 11 }
    OpenSheet { id: opener; app: window; z: 12 }
    PasswordSheet { id: word; app: window; z: 13 }
    RecoverySheet { id: recovery; app: window; z: 14 }
    AskSheet { id: question; app: window }
    Picker { id: picker; onClosed: if (!drawer.open) window.rest() }

    Repeater { // the edges resize the window
        model: window.filled ? [] : [Qt.TopEdge, Qt.BottomEdge, Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge | Qt.LeftEdge, Qt.TopEdge | Qt.RightEdge, Qt.BottomEdge | Qt.LeftEdge, Qt.BottomEdge | Qt.RightEdge]
        MouseArea {
            required property int modelData
            readonly property bool atLeft: modelData & Qt.LeftEdge
            readonly property bool atRight: modelData & Qt.RightEdge
            readonly property bool atTop: modelData & Qt.TopEdge
            readonly property bool atBottom: modelData & Qt.BottomEdge
            readonly property bool corner: (atLeft || atRight) && (atTop || atBottom)
            readonly property int thick: corner ? 10 : 5
            x: atRight ? window.width - thick : atLeft ? 0 : 10
            y: atBottom ? window.height - thick : atTop ? 0 : 10
            width: atLeft || atRight ? thick : window.width - 20
            height: atTop || atBottom ? thick : window.height - 20
            cursorShape: !corner ? (atLeft || atRight ? Qt.SizeHorCursor : Qt.SizeVerCursor) : atLeft === atTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: window.startSystemResize(modelData)
        }
    }
}

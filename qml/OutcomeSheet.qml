// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// How a restoring ended: where everything is now, and what isn't whole.
Sheet {
    id: sheet
    required property var app
    readonly property var desk: app.desk
    readonly property var news: desk.state.restored ?? null
    readonly property var places: news?.places ?? []
    readonly property bool failed: !!news && news.result !== "" && news.result !== "partial"
    onNewsChanged: open = news !== null
    light: true
    glyph: failed ? "error" : news?.result === "partial" ? "warning" : "check-circle"
    tint: failed ? Theme.danger : news?.result === "partial" ? Theme.warning : Theme.good
    title: failed ? qsTr("It couldn't be restored") : news?.result === "partial" ? qsTr("Restored, but not everything") : qsTr("It is restored")
    subtitle: failed || !news ? "" : qsTr("%1 in %n file(s)", "", news.files ?? 0).arg(desk.size(news.bytes ?? 0))
    onDismissed: { desk.tell("Seen"); app.rest(); }
    onAccepted: dismiss()
    Words { visible: sheet.failed; text: sheet.desk.words(sheet.news?.result ?? "") + (sheet.news?.detail ? "\n" + sheet.news.detail : ""); font.pixelSize: 13 }
    Repeater {
        model: sheet.places.slice(0, 6)
        Line { required property string modelData; text: sheet.desk.last(modelData); note: sheet.desk.name(sheet.desk.above(modelData)); Chip { glyph: "open-in-new"; text: qsTr("Show it"); onClicked: sheet.desk.show(parent.parent.modelData) } }
    }
    Words { visible: sheet.places.length > 6; text: qsTr("And %n more.", "", sheet.places.length - 6) }
    Words { visible: (sheet.news?.kept ?? []).length > 0; text: qsTr("What was there before is kept as: %1").arg((sheet.news?.kept ?? []).slice(0, 5).map(k => sheet.desk.last(k)).join(", ")) }
    Line { visible: !!sheet.news?.rest; text: qsTr("Files that are there already stayed as they are"); note: qsTr("Their versions from the backup are in “%1”.").arg(sheet.desk.last(sheet.news?.rest ?? "")); Chip { glyph: "open-in-new"; text: qsTr("Show them"); onClicked: sheet.desk.show(sheet.news.rest) } }
    Line { visible: (sheet.news?.errorCount ?? 0) > 0; tint: Theme.danger; text: qsTr("%n problem(s)", "", sheet.news?.errorCount ?? 0); note: (sheet.news?.damaged ?? []).length ? qsTr("Files that aren't whole have “damaged” in their names.") : ""; Chip { text: qsTr("Which ones"); onClicked: { const news = sheet.news; sheet.app.list(qsTr("What isn't whole"), "", [...(news.lost ?? []).map(n => ({ name: n, note: qsTr("nothing of it could be read") })), ...news.errors.map(e => ({ name: e }))], { glyph: "error" }); } } }
    Words { visible: !sheet.failed; text: qsTr("The files belong to you. Who else owned them can only be restored by the administrator.") }
    buttons: PillButton { primary: true; text: qsTr("Done"); onClicked: sheet.dismiss() }
}

// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The recovery sheet once more, from the wallet.
Sheet {
    id: sheet
    required property var app
    property string password
    glyph: "key"
    cardWidth: 600
    title: qsTr("Recovery sheet")
    subtitle: app.desk.state.target ?? ""
    onDismissed: app.rest()
    onAccepted: dismiss()
    onOpenChanged: if (!open) password = ""
    Recovery { width: parent.width; app: sheet.app; asks: false; target: sheet.app.desk.plan.target ?? ({}); password: sheet.password }
    buttons: PillButton { primary: true; text: qsTr("Done"); onClicked: sheet.dismiss() }
}

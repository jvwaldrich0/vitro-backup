// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// What explains something.
Text {
    width: parent?.width ?? 0
    wrapMode: Text.Wrap
    lineHeight: 1.12
    textFormat: Text.PlainText
    color: Theme.dim
    font.pixelSize: 12
}

// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// A page that is as long as it has to be.
Flickable {
    id: page
    default property alias content: column.data
    property int widest: 720
    contentHeight: column.height + 24
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    interactive: contentHeight > height
    readonly property Item typing: Window.activeFocusItem // what gets the keyboard has to be seen
    onTypingChanged: {
        for (let i = typing; i; i = i.parent)
            if (i === column) {
                const top = typing.mapToItem(column, 0, 0).y, bottom = top + typing.height;
                if (top < contentY || bottom > contentY + height)
                    contentY = Math.max(0, Math.min(contentHeight - height, top < contentY ? top - 12 : bottom + 12 - height));
                return;
            }
    }
    Column {
        id: column
        width: Math.min(page.widest, page.width - 14)
        x: Math.max(4, (page.width - width) / 2)
        y: 4
        spacing: 12
    }
    Thumb { list: page }
}

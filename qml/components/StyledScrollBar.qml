/*
 * Swiftify, a spotify player for desktop
 * Copyright (C) 2026  shred0s
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Swiftify

// a slim pill that shows while scrolling or hovered, then fades away.
T.ScrollBar {
    id: root

    implicitWidth: horizontal ? 100 : (hovered || pressed ? 10 : 6) + leftPadding + rightPadding
    implicitHeight: horizontal ? (hovered || pressed ? 10 : 6) + topPadding + bottomPadding : 100
    padding: 3
    minimumSize: 0.06
    visible: policy !== T.ScrollBar.AlwaysOff && size < 1
    hoverEnabled: true

    Component.onCompleted: {
        const page = parent as Flickable
        if (vertical && page && page.topMargin > 0) {
            page.contentY = page.originY - page.topMargin
        }
    }

    contentItem: Rectangle {
        radius: Appearance.rounding.full
        color: root.pressed ? Appearance.colors.onSurface : Appearance.colors.onSurfaceVariant
        opacity: root.policy === T.ScrollBar.AlwaysOn || root.active || root.hovered ? 0.45 : 0

        Behavior on opacity {
            NumberAnimation { duration: Appearance.duration(root.active ? 100 : 600) }
        }
    }

    Behavior on implicitWidth {
        ElementMoveFast {}
    }
}

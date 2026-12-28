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
import Swiftify

Item {
    id: root

    property list<string> names
    property font font
    property color color

    signal chosen(int index)

    function startOf(index: int): real {
        return index > 0 ? metrics.advanceWidth(names.slice(0, index).join(", ") + ", ") : 0
    }

    function indexAt(x: real): int {
        for (let index = names.length - 1; index > 0; --index) {
            if (x >= startOf(index)) {
                return index
            }
        }
        return 0
    }

    FontMetrics {
        id: metrics
        font: root.font
    }

    Item {
        id: links

        readonly property int current: hover.hovered ? root.indexAt(hover.point.position.x) : -1

        width: Math.min(root.width, Math.ceil(metrics.advanceWidth(root.names.join(", "))))
        height: root.height

        HoverHandler {
            id: hover
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            gesturePolicy: TapHandler.ReleaseWithinBounds
            onTapped: (point) => root.chosen(root.indexAt(point.position.x))
        }

        Rectangle {
            visible: links.current >= 0
            x: root.startOf(links.current)
            y: Math.round((root.height - metrics.height) / 2 + metrics.ascent) + 2
            width: visible ? Math.min(links.width - x, metrics.advanceWidth(root.names[links.current])) : 0
            height: 1
            color: root.color
        }
    }
}

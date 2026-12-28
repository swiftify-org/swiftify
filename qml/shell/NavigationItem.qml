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

// a navigation drawer row: material 3's pill indicator behind the selected
// one, going wavy under the pointer, its icon popping onto a shape of its own;
// a state layer on hover, and room for a trailing control.
T.AbstractButton {
    id: root

    property string symbol
    property url artworkUrl
    property string fallbackKey: text
    property bool selected: false
    property bool showArtwork: false
    /// the shape the icon sits on while selected
    property string iconShape: "cookie9"
    /// keeps its shape with no shapes: the favourite songs' heart
    property bool keepsShape: false
    property alias trailing: trailingSlot.data
    property int indent: 0

    implicitHeight: 40
    hoverEnabled: true
    focusPolicy: Qt.TabFocus

    background: Item {
        WavyClip {
            objectName: "navigationPill"
            anchors.fill: parent
            radius: height / 2
            wavy: root.selected && root.hovered
            depth: 2
            wavelength: 14

            Rectangle {
                objectName: "navigationPillFill"
                anchors.fill: parent
                radius: height / 2
                color: {
                    if (root.selected) {
                        return root.down ? Appearance.colors.secondaryContainerActive
                             : root.hovered ? Appearance.colors.secondaryContainerHover : Appearance.colors.secondaryContainer
                    }
                    return root.down ? Appearance.colors.layer1Active : Qt.alpha(Appearance.colors.layer1Hover, root.hovered ? 1 : 0)
                }

                Behavior on color {
                    ElementMoveFastColor {}
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            visible: root.visualFocus
            radius: Appearance.rounding.full
            color: "transparent"
            border.width: 2
            border.color: Appearance.colors.secondary
        }
    }

    contentItem: Item {
        Row {
            anchors.left: parent.left
            anchors.leftMargin: 16 + root.indent
            anchors.right: trailingSlot.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12

            Item {
                anchors.verticalCenter: parent.verticalCenter
                visible: !root.showArtwork
                width: 24
                height: 24

                MaterialSymbol {
                    anchors.centerIn: parent
                    Reveal.shown: !root.selected
                    text: root.symbol
                    iconSize: 22
                    weight: root.hovered ? 600 : 400
                    color: Appearance.colors.onSurfaceVariant
                }
                ShapeIcon {
                    anchors.centerIn: parent
                    Reveal.shown: root.selected
                    Reveal.overshoot: 2.4
                    size: 30
                    iconSize: 17
                    shape: root.iconShape
                    keepsShape: root.keepsShape
                    symbol: root.symbol
                    color: Appearance.colors.primary
                    iconColor: Appearance.colors.onPrimary
                    hovered: root.hovered
                }
            }

            ArtworkImage {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.showArtwork
                width: 24
                height: 24
                radius: 5
                source: root.artworkUrl
                fallbackKey: root.fallbackKey
            }

            StyledText {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 36
                text: root.text
                elide: Text.ElideRight
                font.pixelSize: Appearance.fontSize.small
                font.weight: root.selected ? Font.DemiBold : Font.Medium
                color: root.selected ? Appearance.colors.onSecondaryContainer : Appearance.colors.onSurface
            }
        }

        Row {
            id: trailingSlot
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
        }
    }

    HoverHandler {
        cursorShape: Qt.PointingHandCursor
    }
}

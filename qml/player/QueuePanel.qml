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
import QtQuick.Controls.Basic
import Swiftify

// Playing Next (QueuePanel): the current song, the user queue, then what
// follows from the playlist. clicking a row jumps to it.
Item {
    id: root

    property MaterialScheme scheme: Appearance.colors

    HoverHandler {
        id: panelHover
    }

    StyledText {
        id: header
        x: 18
        y: 16
        text: qsTr("Playing Next")
        font.pixelSize: Appearance.fontSize.normal
        font.weight: Font.DemiBold
        color: root.scheme.onSurfaceVariant
    }

    ListView {
        id: list
        anchors.fill: parent
        anchors.topMargin: header.y + header.height + 10
        leftMargin: 12
        rightMargin: 12
        bottomMargin: 20
        clip: true
        model: Player.queueEntries
        spacing: 2
        reuseItems: true
        ScrollBar.vertical: StyledScrollBar {}

        OverscrollStretch { target: list }

        header: Column {
            width: list.width - list.leftMargin - list.rightMargin
            spacing: 8
            bottomPadding: Player.hasSong ? 6 : 0

            StyledText {
                Reveal.shown: Player.hasSong
                leftPadding: 6
                text: qsTr("Now Playing")
                font.pixelSize: Appearance.fontSize.smaller
                font.weight: Font.Bold
                color: root.scheme.onSurfaceVariant
            }
            QueueRow {
                width: parent.width
                Reveal.shown: Player.hasSong
                song: Player.currentSong
                current: true
                scheme: root.scheme
            }
        }

        section.property: "section"
        section.delegate: Item {
            id: sectionRow

            required property string section
            readonly property bool isQueue: section === "queue"

            width: list.width - list.leftMargin - list.rightMargin
            height: 30

            StyledText {
                anchors.left: parent.left
                anchors.leftMargin: 6
                anchors.right: clearWrap.shown ? clearWrap.left : parent.right
                anchors.rightMargin: clearWrap.shown ? 8 : 0
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 2
                text: sectionRow.isQueue ? qsTr("Next in Queue") : qsTr("Up Next")
                elide: Text.ElideRight
                font.pixelSize: Appearance.fontSize.smaller
                font.weight: Font.Bold
                color: root.scheme.onSurfaceVariant
            }

            Item {
                id: clearWrap
                readonly property bool shown: sectionRow.isQueue && (panelHover.hovered || clearButton.activeFocus)
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: 2
                width: clearButton.implicitWidth
                height: clearButton.implicitHeight
                visible: sectionRow.isQueue
                opacity: shown ? 1 : 0
                scale: shown ? 1 : 0.92

                Behavior on opacity {
                    ElementMoveFast {}
                }
                Behavior on scale {
                    ElementMoveFast {}
                }

                RippleButton {
                    id: clearButton
                    scheme: root.scheme
                    buttonRadius: Appearance.rounding.full
                    topPadding: 0
                    bottomPadding: 0
                    leftPadding: 10
                    rightPadding: 10
                    implicitHeight: 24
                    backgroundItem.implicitHeight: 24
                    colBackground: "transparent"
                    colBackgroundHover: Qt.rgba(root.scheme.primary.r, root.scheme.primary.g, root.scheme.primary.b, 0.08)
                    colRipple: Qt.rgba(root.scheme.primary.r, root.scheme.primary.g, root.scheme.primary.b, 0.14)
                    onClicked: Player.clearUserQueue()

                    contentItem: StyledText {
                        text: qsTr("Clear")
                        font.pixelSize: Appearance.fontSize.smaller
                        font.weight: Font.DemiBold
                        color: root.scheme.primary
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }

        delegate: QueueRow {
            required song
            required property bool userQueued
            width: list.width - list.leftMargin - list.rightMargin
            inUserQueue: userQueued
            scheme: root.scheme
            onClicked: Player.playFromQueue(song)
        }
    }

    EmptyState {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 40
        width: parent.width - 32
        Reveal.shown: Player.queueEntries.count === 0
        symbol: "queue_music"
        title: qsTr("Queue Empty")
        description: UiState.catchphrase
    }
}

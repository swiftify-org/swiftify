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

// Playing Next in the immersive player (FullscreenQueue): the playing song,
// then the rest. when the queue steps on, the rows follow one after another
// (StaggeredListMotion): each starts a little later than the one above, up to
// the twelfth, so the column arrives as a wave rather than a block.
Item {
    id: root

    property MaterialScheme scheme: PlayerStyle.darkScheme

    // StaggeredListMotion's numbers
    readonly property int settleMs: 420
    readonly property int stepMs: 30
    readonly property int depth: 12

    HoverHandler {
        id: panelHover
    }

    EmptyState {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 80
        Reveal.shown: !Player.hasSong && Player.queueEntries.count === 0
        scheme: root.scheme
        symbol: "queue_music"
        title: qsTr("Queue Empty")
        description: UiState.catchphrase
    }

    Component {
        id: sectionHeader

        Item {
            id: sectionRow

            required property string section
            readonly property bool isQueue: section === "queue"

            width: list.width - list.leftMargin - list.rightMargin
            height: 28

            StyledText {
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.right: clearWrap.shown ? clearWrap.left : parent.right
                anchors.rightMargin: clearWrap.shown ? 8 : 0
                anchors.verticalCenter: parent.verticalCenter
                text: sectionRow.isQueue ? qsTr("Next in Queue") : qsTr("Up Next")
                elide: Text.ElideRight
                font.pixelSize: Appearance.fontSize.smaller
                font.weight: Font.Bold
                color: Qt.rgba(1, 1, 1, 0.56)
            }

            Item {
                id: clearWrap
                readonly property bool shown: sectionRow.isQueue && (panelHover.hovered || clearButton.activeFocus)
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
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
                    colBackgroundHover: Qt.rgba(1, 1, 1, 0.10)
                    colRipple: Qt.rgba(1, 1, 1, 0.16)
                    onClicked: Player.clearUserQueue()

                    contentItem: StyledText {
                        text: qsTr("Clear")
                        font.pixelSize: Appearance.fontSize.smaller
                        font.weight: Font.DemiBold
                        color: Qt.rgba(1, 1, 1, 0.84)
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
    }

    ListView {
        id: list
        anchors.fill: parent
        Reveal.shown: Player.hasSong || Player.queueEntries.count > 0
        model: Player.queueEntries
        spacing: 10
        topMargin: 30
        bottomMargin: 30
        leftMargin: 8
        rightMargin: 8
        // the fade hides lines scrolled past the edge, the clip keeps them
        // from taking clicks meant for the top bar
        clip: true

        OverscrollStretch { target: list }

        layer.enabled: true
        layer.textureSize: Qt.size(Math.ceil(width * (Settings.zoom > 0 ? Settings.zoom : 1) * (Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1)),
                                   Math.ceil(height * (Settings.zoom > 0 ? Settings.zoom : 1) * (Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1)))
        layer.smooth: true
        layer.effect: ShaderEffect {
            property variant source
            property real edge: 0.08
            fragmentShader: "qrc:/shaders/edge_fade.frag.qsb"
        }

        header: Item {
            width: list.width - list.leftMargin - list.rightMargin
            height: Player.hasSong ? current.implicitHeight + list.spacing : 0

            ImmersiveQueueRow {
                id: current
                width: parent.width
                Reveal.shown: Player.hasSong
                song: Player.currentSong
                current: true
                scheme: root.scheme
            }
        }

        section.property: "section"
        section.delegate: Player.userQueue.count > 0 ? sectionHeader : null

        delegate: ImmersiveQueueRow {
            required song
            required property bool userQueued
            width: list.width - list.leftMargin - list.rightMargin
            inUserQueue: userQueued
            scheme: root.scheme
            onClicked: Player.playFromQueue(song)
        }

        displaced: Transition {
            enabled: !Appearance.performanceMode
            SequentialAnimation {
                PauseAnimation { duration: Math.min(Math.max(ViewTransition.index, 0), root.depth) * root.stepMs }
                NumberAnimation {
                    property: "y"
                    duration: root.settleMs
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Appearance.curves.expressiveDefaultSpatial
                }
            }
        }
        add: Transition {
            enabled: !Appearance.performanceMode
            SequentialAnimation {
                PauseAnimation { duration: Math.min(Math.max(ViewTransition.index, 0), root.depth) * root.stepMs }
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: root.settleMs; easing.type: Easing.OutCubic }
            }
        }
        remove: Transition {
            enabled: !Appearance.performanceMode
            NumberAnimation { property: "opacity"; to: 0; duration: 180; easing.type: Easing.OutCubic }
        }
    }
}

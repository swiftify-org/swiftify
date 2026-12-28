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

    property MaterialScheme scheme: PlayerStyle.darkScheme

    implicitHeight: 84

    component Time: StyledText {
        anchors.verticalCenter: seek.verticalCenter
        width: 48
        tabularNumbers: true
        font.pixelSize: Appearance.fontSize.smallest + 1
        color: Qt.rgba(1, 1, 1, 0.7)
    }
    component Skip: TransportButton {
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        scheme: root.scheme
        size: 40
        iconSize: 28
        alwaysFilled: true
        hoverShape: "arrow"
        iconColor: "white"
        colBackgroundHover: "transparent"
    }

    Time {
        id: elapsed
        anchors.left: parent.left
        horizontalAlignment: Text.AlignRight
        text: Format.playbackTime(seek.displayPositionMs)
    }
    SeekBar {
        id: seek
        anchors.left: elapsed.right
        anchors.right: remaining.left
        anchors.margins: 12
        anchors.top: parent.top
        height: 18
        scheme: root.scheme
        followsCrossfade: true
        activeColor: PlayerStyle.primary
        trackColor: Qt.rgba(1, 1, 1, 0.2)
    }
    Time {
        id: remaining
        anchors.right: parent.right
        text: "−" + Format.playbackTime(Math.max(seek.durationMs - seek.displayPositionMs, 0))
    }

    ArtworkImage {
        id: cover
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: 52
        height: 52
        radius: 8
        source: Player.currentSong.artworkUrl
    }
    Column {
        anchors.left: cover.right
        anchors.leftMargin: 12
        anchors.right: transport.left
        anchors.rightMargin: 16
        anchors.verticalCenter: cover.verticalCenter
        spacing: 2

        StyledText {
            width: parent.width
            text: Player.currentSong.name
            elide: Text.ElideRight
            font.weight: Font.DemiBold
            color: "white"
        }
        StyledText {
            id: artists
            width: parent.width
            text: Player.currentSong.artists
            elide: Text.ElideRight
            font.pixelSize: Appearance.fontSize.smaller
            color: Qt.rgba(1, 1, 1, 0.62)

            ArtistLinks {
                anchors.fill: parent
                names: Player.currentSong.artistLinks
                font: artists.font
                color: artists.color
                onChosen: (index) => UiState.goToArtist(Player.currentSong, index)
            }
        }
    }

    Row {
        id: transport
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: cover.verticalCenter
        spacing: 18

        Skip {
            effect: TransportButton.NudgeLeft
            symbol: "skip_previous"
            hoverAngle: -90
            enabled: Player.canSkipBackward
            tooltip: qsTr("Previous song")
            onClicked: Player.skipBackward()
        }
        PlayButton {
            anchors.verticalCenter: parent.verticalCenter
            width: 48
            height: 48
            color: "white"
            hoverColor: "#ececec"
            iconColor: "black"
            onClicked: Player.togglePlayback()
        }
        Skip {
            effect: TransportButton.NudgeRight
            symbol: "skip_next"
            hoverAngle: 90
            enabled: Player.canSkipForward
            tooltip: qsTr("Next song")
            onClicked: Player.skipForward()
        }
    }
}

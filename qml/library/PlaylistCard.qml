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

MediaCard {
    id: root

    property playlist playlist
    readonly property bool pinned: Library.pinsRevision >= 0 && Library.isPinned(playlist.id)
    readonly property bool starting: playlist.valid && Library.startingPlaylistId === playlist.id

    artworkUrl: playlist.artworkUrl
    fallbackKey: playlist.id.length > 0 ? playlist.id : playlist.name
    placeholderSymbol: "queue_music"
    title: playlist.name
    badgeSymbol: ""
    onClicked: Library.selectPlaylist(playlist)
    onSecondaryClicked: UiState.playlistMenuRequested(playlist)

    Loader {
        x: root.artworkSize - width - 10
        y: root.artworkSize - height - 10
        active: root.hovered || root.starting
        sourceComponent: PlayButton {
            objectName: "playlistPlayButton"
            width: 42
            height: 42
            focusPolicy: Qt.NoFocus
            playing: false
            tooltip: qsTr("Play")
            iconColor: root.starting ? "transparent" : Appearance.colors.onPrimary
            onClicked: Library.playPlaylist(root.playlist)

            LoadingSpinner {
                anchors.centerIn: parent
                width: 26
                height: 26
                visible: root.starting
                color: Appearance.colors.onPrimary
            }
        }
    }

    Loader {
        x: root.artworkSize - width - 8
        y: 8
        active: root.hovered || root.pinned
        sourceComponent: IconButton {
            id: pin
            objectName: "playlistPinButton"
            focusPolicy: Qt.NoFocus
            size: 30
            iconSize: 16
            symbol: root.pinned && hovered ? "keep_off" : "push_pin"
            alwaysFilled: root.pinned
            iconColor: "white"
            colBackground: Qt.rgba(0, 0, 0, 0.55)
            colBackgroundHover: Qt.rgba(0, 0, 0, 0.75)
            colRipple: Qt.rgba(1, 1, 1, 0.24)
            tooltip: root.pinned ? qsTr("Unpin Playlist") : qsTr("Pin Playlist")
            onClicked: {
                if (!root.pinned) {
                    UiState.burst(pin, "pin")
                }
                Qt.callLater(Library.togglePinned, root.playlist)
            }
        }
    }
}

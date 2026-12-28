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

StyledMenu {
    id: root

    property playlist playlist
    readonly property bool pinned: Library.pinsRevision >= 0 && Library.isPinned(playlist.id)
    readonly property bool editable: playlist.isLocal || playlist.isCollaborative
        || (Library.profileId.length > 0 && playlist.ownerId === Library.profileId)

    StyledMenuItem {
        text: qsTr("Play")
        symbol: "play_arrow"
        onTriggered: Library.playPlaylist(root.playlist)
    }
    StyledMenuItem {
        id: pinItem
        objectName: "playlistPinItem"
        text: root.pinned ? qsTr("Unpin Playlist") : qsTr("Pin Playlist")
        symbol: root.pinned ? "keep_off" : "keep"
        onTriggered: {
            if (!root.pinned) {
                UiState.burst(pinItem, "pin")
            }
            Library.togglePinned(root.playlist)
        }
    }
    StyledMenuSeparator {
        visible: root.editable
        height: visible ? implicitHeight : 0
    }
    StyledMenuItem {
        visible: root.editable
        height: visible ? implicitHeight : 0
        text: qsTr("Delete Playlist")
        symbol: "delete"
        destructive: true
        onTriggered: UiState.deletePlaylistRequested(root.playlist)
    }
}

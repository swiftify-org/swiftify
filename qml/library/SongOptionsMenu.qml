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

// SongOptionsContent: save, go to album or artist, queue, and add to
// or remove from a playlist. one instance per window, anchored to the button
// that opened it or placed at the pointer on right-click.
// a file of the person's own is nothing spotify knows: it queues, shows
// where it is kept, and goes in playlists made on this computer.
StyledMenu {
    id: root

    property song song
    property bool allowsPlaylistRemoval: false
    property bool allowsQueueRemoval: false
    readonly property bool saved: Library.savedRevision >= 0 && Library.isSaved(song.uri)
    property var editablePlaylists: []
    readonly property bool local: song.isLocalFile
    property Item currentAnchor
    // stationary copy of the trigger button so animations on the button do not
    // move the popup, while CloseOnPressOutsideParent lets the button toggle it
    readonly property Item popupAnchor: Item {}

    onClosed: currentAnchor = null

    function openFor(target: song, allowsRemoval: bool, allowsQueueRemove: bool, anchor: Item) {
        if (anchor && visible && currentAnchor === anchor) {
            close()
            return
        }
        song = target
        allowsPlaylistRemoval = allowsRemoval
        allowsQueueRemoval = allowsQueueRemove
        editablePlaylists = target.isLocalFile ? LocalFiles.playlistChoices() : Library.editablePlaylists()
        currentAnchor = anchor
        const list = contentItem as ListView
        if (list) {
            list.forceLayout()
        }
        if (anchor && anchor.parent) {
            const popupParent = anchor.Window.window ? anchor.Window.window.contentItem : anchor.parent
            const position = anchor.parent.mapToItem(popupParent, anchor.x, anchor.y)
            popupAnchor.parent = popupParent
            popupAnchor.x = position.x
            popupAnchor.y = position.y
            popupAnchor.width = anchor.width
            popupAnchor.height = anchor.height
            closePolicy = T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
            popup(popupAnchor, 0, popupAnchor.height)
        } else {
            if (popupAnchor.parent) {
                parent = popupAnchor.parent
            }
            closePolicy = T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
            popup()
        }
    }

    StyledMenuItem {
        id: saveItem
        visible: !root.local
        height: visible ? implicitHeight : 0
        text: root.saved ? qsTr("Remove from Songs") : qsTr("Save to Songs")
        symbol: root.saved ? "star" : "star"
        onTriggered: {
            if (!root.saved) {
                UiState.burst(saveItem, "hearts")
            }
            Library.toggleSaved(root.song)
        }
    }
    StyledMenuItem {
        visible: root.local
        height: visible ? implicitHeight : 0
        text: qsTr("Edit Info…")
        symbol: "edit_note"
        onTriggered: UiState.editLocalTrackRequested(root.song)
    }
    StyledMenuItem {
        visible: root.local
        height: visible ? implicitHeight : 0
        text: App.macOS ? qsTr("Show in Finder") : qsTr("Show in Folder")
        symbol: "folder_open"
        onTriggered: App.openUrl(root.song.uri.substring(0, root.song.uri.lastIndexOf("/")))
    }
    StyledMenuSeparator {
        visible: !root.local
        height: visible ? implicitHeight : 0
    }
    StyledMenuItem {
        visible: !root.local && root.song.albumName.length > 0
        height: visible ? implicitHeight : 0
        text: qsTr("Go to Album")
        symbol: "album"
        onTriggered: UiState.goToAlbum(root.song)
    }
    StyledMenuItem {
        visible: !root.local && root.song.artists.length > 0
        height: visible ? implicitHeight : 0
        text: qsTr("Go to Artist")
        symbol: "person"
        onTriggered: UiState.goToArtist(root.song)
    }
    StyledMenuItem {
        visible: !root.local && root.song.shareUrl.length > 0
        height: visible ? implicitHeight : 0
        text: qsTr("Copy Link")
        symbol: "link"
        onTriggered: {
            App.copyToClipboard(root.song.shareUrl)
            UiState.toastRequested(qsTr("Song link copied"))
        }
    }
    StyledMenuSeparator {}
    StyledMenuItem {
        text: qsTr("Play Next")
        symbol: "queue_play_next"
        onTriggered: Player.playNext(root.song)
    }
    StyledMenuItem {
        text: qsTr("Add to Queue")
        symbol: "playlist_add"
        onTriggered: Player.playLast(root.song)
    }

    StyledMenu {
        id: addMenu
        title: qsTr("Add to Playlist")

        Instantiator {
            model: root.editablePlaylists

            StyledMenuItem {
                id: playlistItem
                required property var modelData
                text: modelData.name
                onTriggered: {
                    UiState.burst(playlistItem, "playlist")
                    Library.addToPlaylist(root.song, playlistItem.modelData)
                }
            }

            onObjectAdded: (index, object) => addMenu.insertItem(index, object as StyledMenuItem)
            onObjectRemoved: (index, object) => addMenu.removeItem(object as StyledMenuItem)
        }

        // spotify's playlists hold spotify's songs, and a file starts a
        // playlist of files
        StyledMenuSeparator {
            visible: root.local && root.editablePlaylists.length > 0
            height: visible ? implicitHeight : 0
        }
        StyledMenuItem {
            visible: root.local
            height: visible ? implicitHeight : 0
            text: qsTr("New Playlist…")
            symbol: "add"
            onTriggered: UiState.createLocalPlaylistRequested(root.song)
        }
    }

    StyledMenuSeparator {
        visible: root.allowsPlaylistRemoval || root.allowsQueueRemoval
        height: visible ? implicitHeight : 0
    }
    StyledMenuItem {
        visible: root.allowsPlaylistRemoval
        height: visible ? implicitHeight : 0
        text: qsTr("Remove from Playlist")
        symbol: "delete"
        destructive: true
        onTriggered: Library.removeFromSelectedPlaylist(root.song)
    }
    StyledMenuItem {
        visible: root.allowsQueueRemoval
        height: visible ? implicitHeight : 0
        text: qsTr("Remove from Queue")
        symbol: "delete"
        destructive: true
        onTriggered: Player.removeFromUserQueue(root.song)
    }
}

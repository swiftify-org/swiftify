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
import QtQuick.Templates as T
import Swiftify

StyledDialog {
    id: root

    property playlist playlist
    readonly property string query: Library.songFinderQuery.trim()

    function openFor(target: playlist) {
        playlist = target
        open()
        Library.suggestSongs()
        search.focusField()
    }

    preferredWidth: 600
    headline: qsTr("Add to “%1”").arg(playlist.name)
    symbol: "playlist_add"
    iconShape: "clamShell"
    onClosed: Library.closeSongFinder()

    MusicPicker {
        id: picker
        visible: false
        playlistId: root.playlist.id
    }

    SearchField {
        id: search
        objectName: "addSongsSearch"
        width: parent.width
        placeholder: qsTr("Search for songs")
        onTextChanged: Library.songFinderQuery = text
    }

    Item {
        width: parent.width
        height: 32

        StyledText {
            anchors.left: parent.left
            anchors.right: more.left
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: root.query.length > 0 ? qsTr("Results") : qsTr("Suggested Songs")
            font.weight: Font.DemiBold
        }
        IconButton {
            id: more
            objectName: "moreSuggestions"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: root.query.length === 0
            enabled: !Library.findingSongs
            size: 32
            iconSize: 20
            symbol: "refresh"
            tooltip: qsTr("Other Suggestions")
            onClicked: Library.suggestSongs()
        }
    }

    ListView {
        id: list
        objectName: "addSongsList"
        width: parent.width
        height: Math.max(120, Math.min(420, (root.parent ? root.parent.height : 700) - 300))
        clip: true
        model: Library.foundSongs
        ScrollBar.vertical: StyledScrollBar {}

        OverscrollBounce { target: list }

        LoadingSpinner {
            anchors.centerIn: parent
            visible: Library.findingSongs && list.count === 0
        }
        EmptyState {
            anchors.centerIn: parent
            Reveal.shown: !Library.findingSongs && list.count === 0
            symbol: root.query.length > 0 ? "search_off" : "music_note"
            title: root.query.length > 0 ? qsTr("No Results for “%1”").arg(root.query) : qsTr("No Suggestions")
            description: root.query.length > 0 ? qsTr("Check the spelling or try a new search.")
                                               : qsTr("Spotify has none for this playlist right now.")
        }

        delegate: T.AbstractButton {
            id: row

            required property song song
            readonly property bool added: Library.playlistSongs.count >= 0 && Library.playlistHolds(song.uri)
            property bool adding: false

            width: ListView.view.width
            height: 56
            hoverEnabled: true
            focusPolicy: Qt.TabFocus
            enabled: !added && !adding
            onClicked: {
                adding = true
                Library.addToPlaylist(song, root.playlist)
            }

            Connections {
                target: Library
                function onSongAddFinished(uri: string, playlist: playlist, ok: bool) {
                    if (uri === row.song.uri) {
                        row.adding = false
                    }
                }
            }

            background: Rectangle {
                radius: 8
                color: Qt.alpha(Appearance.colors.onSurface, row.enabled && (row.hovered || row.visualFocus) ? 0.06 : 0)
            }

            contentItem: Item {
                ArtworkImage {
                    id: cover
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: 42
                    height: 42
                    radius: 6
                    source: row.song.artworkUrl
                }
                Column {
                    anchors.left: cover.right
                    anchors.leftMargin: 12
                    anchors.right: mark.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3

                    StyledText {
                        width: parent.width
                        text: row.song.name
                        elide: Text.ElideRight
                    }
                    StyledText {
                        width: parent.width
                        text: row.song.artists
                        elide: Text.ElideRight
                        font.pixelSize: Appearance.fontSize.smaller
                        color: Appearance.colors.onSurfaceVariant
                    }
                }
                Item {
                    id: mark
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24
                    height: 24

                    MaterialSymbol {
                        anchors.centerIn: parent
                        visible: !row.adding
                        text: row.added ? "check" : "add"
                        iconSize: 22
                        color: row.added ? Appearance.colors.primary : Appearance.colors.onSurfaceVariant
                    }
                    LoadingSpinner {
                        anchors.fill: parent
                        visible: row.adding
                    }
                }
            }

            HoverHandler {
                cursorShape: row.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            }
        }
    }

    buttons: [
        TextButton {
            objectName: "addLocalFiles"
            variant: TextButton.Text
            text: qsTr("Add Local Files…")
            tooltip: qsTr("They stay on this computer and play only here")
            busy: LocalFiles.copying
            onClicked: picker.pickFiles()
        },
        TextButton {
            variant: TextButton.Tonal
            text: qsTr("Done")
            onClicked: root.accept()
        }
    ]
}

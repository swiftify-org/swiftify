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

// a playlist (PlaylistDetailView)
Item {
    id: root

    /// the playlist it opened on. a page kept behind a newer one (PageHost)
    /// holds on to its own rather than following the library elsewhere
    property playlist playlist
    readonly property alias scroller: page

    Binding {
        target: root
        property: "playlist"
        value: Library.selectedPlaylist
        when: root.visible
        restoreMode: Binding.RestoreNone
    }
    readonly property bool filterActive: Library.playlistFilterQuery.trim().length > 0
    readonly property int files: LocalFiles.filesRevision >= 0 ? LocalFiles.filesIn(playlist.id) : 0

    EmptyState {
        anchors.centerIn: parent
        Reveal.shown: !root.playlist.valid
        symbol: "queue_music"
        title: qsTr("Playlist Unavailable")
    }

    readonly property bool wantsSuggestions: visible && Session.connected && page.takesSuggestions && page.nearsEnd
    onWantsSuggestionsChanged: Qt.callLater(askForSuggestions)

    function askForSuggestions() {
        page.forceLayout()
        if (wantsSuggestions) {
            Library.loadSuggestedSongs()
        }
    }

    Connections {
        target: Library
        enabled: root.visible
        function onSongAddFinished(uri: string, playlist: playlist, ok: bool) {
            const before = page.footerItem ? page.footerItem.y : 0
            if (!ok || playlist.id !== root.playlist.id || !page.takesSuggestions || before > page.contentY + page.height) {
                return
            }
            page.forceLayout()
            const end = page.originY + page.contentHeight + page.bottomMargin - page.height
            page.contentY = Math.max(page.contentY, Math.min(end, page.contentY + page.footerItem.y - before))
        }
    }

    SongListPage {
        id: page

        readonly property bool takesSuggestions: Library.selectedPlaylistEditable && !root.playlist.isLocal
                                                 && !Library.loadingSongs && !root.filterActive
        readonly property bool nearsEnd: footerItem !== null && footerItem.y < contentY + 2 * height

        anchors.fill: parent
        Reveal.shown: root.playlist.valid
        footer: SuggestedSongs {
            width: page.width
            height: visible ? implicitHeight : 0
            visible: page.takesSuggestions && (Library.suggestedSongs.count > 0 || Library.suggestingSongs)
            playlist: root.playlist
        }
        songs: Library.displayedPlaylistSongs
        loading: Library.loadingSongs
        allowsPlaylistRemoval: Library.selectedPlaylistEditable
        reorderable: Library.canReorderPlaylist
        showsEmpty: Library.playlistSongs.count === 0 || Library.displayedPlaylistSongs.count === 0
        emptySymbol: Library.playlistSongs.count === 0 ? "music_note" : "search_off"
        emptyTitle: Library.playlistSongs.count === 0 ? qsTr("No Songs") : qsTr("No Results for “%1”").arg(Library.playlistFilterQuery.trim())
        emptyDescription: Library.playlistSongs.count > 0 ? qsTr("Check the spelling or try a new search.") : root.playlist.isLocal ? qsTr("Add tracks from anywhere on your computer, or drop them here.") : Library.selectedPlaylistEditable ? qsTr("The plus above finds songs by name.") : ""

        MusicPicker {
            id: trackPicker
            playlistId: root.playlist.isLocal ? root.playlist.id : ""
        }

        hero: CollectionHero {
            artworkUrl: root.playlist.artworkUrl
            fallbackKey: root.playlist.id.length > 0 ? root.playlist.id : root.playlist.name
            kind: root.playlist.isLocal ? "LOCAL PLAYLIST" : "PLAYLIST"
            title: root.playlist.name
            description: root.playlist.description
            facts: Format.joined([root.playlist.ownerDisplayName, Format.songCount(root.playlist.songCount + root.files), Format.totalDuration(Library.playlistSongs.totalDurationMs)], "  •  ")

            actions: [
                TextButton {
                    id: playButton
                    objectName: "playButton"
                    // a little wider than its words, and as wide as shuffle
                    // beside it, whose words are longer
                    width: iconOnly ? compactSize : Math.max(naturalWidth + 28, shuffleButton.naturalWidth)
                    iconOnly: parent ? parent.compactActions : false
                    compactSize: parent ? parent.actionSize : 48
                    implicitHeight: iconOnly ? compactSize : 48
                    wavy: true
                    symbol: "play_arrow"
                    burst: "play"
                    text: qsTr("Play")
                    enabled: Library.displayedPlaylistSongs.count > 0
                    onClicked: Player.playInOrder(Library.displayedPlaylistSongs)
                },
                // play's twin in the primary's softer tone
                TextButton {
                    id: shuffleButton
                    objectName: "shuffleButton"
                    width: playButton.width
                    iconOnly: parent ? parent.compactActions : false
                    compactSize: parent ? parent.actionSize : 48
                    implicitHeight: iconOnly ? compactSize : 48
                    wavy: true
                    symbol: "shuffle"
                    burst: "play"
                    text: qsTr("Shuffle")
                    colBackground: shuffleButton.scheme.primaryContainer
                    colBackgroundHover: shuffleButton.scheme.primaryContainerHover
                    colRipple: shuffleButton.scheme.primaryContainerActive
                    labelColor: shuffleButton.scheme.onPrimaryContainer
                    enabled: Library.displayedPlaylistSongs.count > 0
                    onClicked: Player.shufflePlay(Library.displayedPlaylistSongs)
                },
                IconButton {
                    objectName: "addSongsButton"
                    visible: !root.playlist.isLocal && Library.selectedPlaylistEditable
                    size: parent ? parent.actionSize : 48
                    iconSize: 28
                    symbol: "add"
                    tooltip: qsTr("Add Songs")
                    enabled: !Library.loadingSongs
                    onClicked: UiState.beginAddSongs()
                },
                // a playlist made here takes tracks from anywhere: copies,
                // so the originals can move or go
                TextButton {
                    visible: root.playlist.isLocal
                    iconOnly: parent ? parent.compactActions : false
                    compactSize: parent ? parent.actionSize : 48
                    implicitHeight: iconOnly ? compactSize : 48
                    variant: TextButton.Tonal
                    symbol: "add"
                    text: qsTr("Add Tracks")
                    busy: LocalFiles.copying
                    onClicked: trackPicker.pickFiles()
                }
            ]
        }
    }
}

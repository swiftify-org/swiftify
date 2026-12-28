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

Column {
    id: root

    property playlist playlist
    readonly property real margin: Appearance.sizes.pageMargin
    readonly property real rowHeight: 58

    Item {
        x: root.margin
        width: root.width - 2 * root.margin
        height: 76

        TitleText {
            anchors.left: parent.left
            anchors.right: more.left
            anchors.verticalCenter: more.verticalCenter
            elide: Text.ElideRight
            text: qsTr("Suggested Songs")
            font.pixelSize: Appearance.fontSize.title
            font.weight: Font.Bold
        }
        IconButton {
            id: more
            objectName: "refreshSuggestedSongs"
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 10
            enabled: !Library.suggestingSongs
            size: 36
            iconSize: 20
            symbol: "refresh"
            tooltip: qsTr("Other Suggestions")
            onClicked: Library.refreshSuggestedSongs()
        }
    }

    Item {
        width: root.width
        height: 5 * root.rowHeight
        visible: Library.suggestedSongs.count === 0

        LoadingSpinner { anchors.centerIn: parent }
    }

    Repeater {
        model: Library.suggestedSongs

        delegate: SongRow {
            id: row

            property bool adding: false

            x: root.margin
            width: root.width - 2 * root.margin
            songs: Library.suggestedSongs
            showsNumber: false
            extraButton: TextButton {
                objectName: "addSuggestedSong"
                implicitWidth: naturalWidth - 16
                implicitHeight: 32
                leftPadding: 16
                rightPadding: 16
                variant: TextButton.Outlined
                text: qsTr("Add")
                busy: row.adding
                enabled: !row.adding
                onClicked: {
                    row.adding = true
                    Library.addToPlaylist(row.song, root.playlist)
                }
            }

            Connections {
                target: Library
                function onSongAddFinished(uri: string, playlist: playlist, ok: bool) {
                    if (uri === row.song.uri) {
                        row.adding = false
                    }
                }
            }
        }
    }
}

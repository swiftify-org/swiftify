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

// the head of a playlist, album, artist or favourites page: glowing artwork
// on a soft burst in its own colour, beside a kind chip, the title, a
// description and the facts as chips, with the page's buttons underneath.
Item {
    id: root

    property url artworkUrl
    property bool circular: false
    property string kind
    property string title
    property string fallbackKey: title
    property string description
    property list<string> descriptionLinks
    property string facts
    property real titleSize: 34
    property alias actions: actionSlot.data
    property alias artwork: artworkSlot.data
    signal descriptionLinkChosen(int index)

    readonly property real sideArtworkSpace: width - 2 * Appearance.sizes.pageMargin - 24 - 220
    readonly property bool stacked: sideArtworkSpace < 160
    readonly property real artworkSize: stacked ? Math.min(176, (width - 2 * Appearance.sizes.pageMargin) * 0.5)
                                              : Math.min(Appearance.sizes.headerArtwork, sideArtworkSpace)

    implicitHeight: stacked ? artworkSize + details.implicitHeight + 100
                            : Math.max(artworkSize, details.implicitHeight) + 80

    // the collection's own scatter of faint shapes, behind it all
    Stickers {
        anchors.fill: parent
        key: root.kind + root.title
        count: 5
        minimumSize: 80
        maximumSize: 230
    }

    Item {
        id: artworkBox
        // how the page host finds it, to fly its cover home on the way back
        objectName: "heroArtwork"
        x: Appearance.sizes.pageMargin
        y: 40
        width: root.artworkSize
        height: width

        /// a clicked cover is flying in to land here; until it does, the
        /// page's own stays hidden under it
        readonly property bool awaitingFlight: UiState.heroTarget === artworkBox
        readonly property bool ready: artworkSlot.children.length > 0 || cover.ready

        Component.onCompleted: {
            if (UiState.claimHero(artworkBox)) {
                cover.standInSize = UiState.heroBaseSize
            }
        }

        Binding {
            target: UiState
            property: "heroReady"
            value: artworkBox.ready
            when: artworkBox.awaitingFlight
        }


        ArtworkGlow {
            anchors.fill: parent
            visible: artworkSlot.children.length === 0
            opacity: artworkBox.awaitingFlight ? 0 : 1
            source: root.artworkUrl
            circular: root.circular
            intensity: 0.24
            glowRadius: 30

            Behavior on opacity {
                NumberAnimation { duration: Appearance.duration(320); easing.type: Easing.OutCubic }
            }
        }

        ArtworkImage {
            id: cover
            anchors.fill: parent
            visible: artworkSlot.children.length === 0
            opacity: artworkBox.awaitingFlight ? 0 : 1
            source: root.artworkUrl
            fallbackKey: root.fallbackKey
            circular: root.circular
            standInSize: 24
        }

        Item {
            id: artworkSlot
            anchors.fill: parent
            opacity: artworkBox.awaitingFlight ? 0 : 1
        }
    }

    Column {
        id: details
        objectName: "heroDetails"
        x: root.stacked ? Appearance.sizes.pageMargin : artworkBox.x + artworkBox.width + 24
        y: root.stacked ? artworkBox.y + artworkBox.height + 20
                        : 40 + Math.max(0, artworkBox.height - implicitHeight)
        width: Math.max(0, root.width - x - Appearance.sizes.pageMargin)
        spacing: 9

        // the kind, as a chip with a symbol
        Rectangle {
            width: Math.min(parent.width, kindRow.implicitWidth + 20)
            height: 26
            radius: height / 2
            color: Appearance.colors.primaryContainer

            Row {
                id: kindRow
                anchors.centerIn: parent
                spacing: 5

                MaterialSymbol {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.kind === "ALBUM" ? "album" : root.kind === "ARTIST" ? "person"
                        : root.kind === "LOCAL FILES" ? "folder" : "queue_music"
                    iconSize: 15
                    fill: 1
                    color: Appearance.colors.onPrimaryContainer
                }
                StyledText {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTranslate("CollectionKind", root.kind)
                    font.pixelSize: Appearance.fontSize.smallest
                    font.weight: Font.Bold
                    font.letterSpacing: 0.8
                    color: Appearance.colors.onPrimaryContainer
                }
            }
        }

        TitleText {
            width: parent.width
            text: root.title
            maximumLineCount: 2
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            font.pixelSize: root.titleSize
            font.weight: Font.Bold
        }

        StyledText {
            id: descriptionText
            width: parent.width
            visible: root.description.length > 0
            text: root.description
            maximumLineCount: root.descriptionLinks.length > 0 ? 1 : 3
            wrapMode: root.descriptionLinks.length > 0 ? Text.NoWrap : Text.Wrap
            elide: Text.ElideRight
            color: Appearance.colors.onSurfaceVariant

            ArtistLinks {
                anchors.fill: parent
                names: root.descriptionLinks
                font: descriptionText.font
                color: descriptionText.color
                onChosen: (index) => root.descriptionLinkChosen(index)
            }
        }

        // the facts, a chip each
        Flow {
            width: parent.width
            visible: root.facts.length > 0
            spacing: 6

            Repeater {
                model: root.facts.split("  •  ")

                Rectangle {
                    id: chip

                    required property string modelData

                    visible: modelData.length > 0
                    width: Math.min(parent.width, factText.implicitWidth + 18)
                    height: 24
                    radius: height / 2
                    color: Appearance.colors.surfaceContainerHigh

                    StyledText {
                        id: factText
                        anchors.centerIn: parent
                        width: Math.max(0, parent.width - 18)
                        elide: Text.ElideRight
                        text: chip.modelData
                        font.pixelSize: Appearance.fontSize.smaller
                        color: Appearance.colors.onSurfaceVariant
                    }
                }
            }
        }

        Flow {
            id: actionSlot
            objectName: "heroActions"
            width: parent.width
            readonly property bool compactActions: width < 130
            readonly property real actionSize: Math.max(28, Math.min(48, (width - 30) / 4))
            topPadding: 6
            spacing: 10
        }
    }
}

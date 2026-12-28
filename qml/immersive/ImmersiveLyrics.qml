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
import QtQuick.Effects
import Swiftify

// the immersive lyrics (FullscreenLyrics): large bold lines, the sung one
// bright and picked out by a pill, kept in the middle, the column fading out
// at its edges. clicking a synchronised line flashes it and seeks there.
Item {
    id: root

    property MaterialScheme scheme: PlayerStyle.darkScheme
    property int fontSize: 30

    onFontSizeChanged: Qt.callLater(list.follow, false)
    onWidthChanged: Qt.callLater(list.follow, false)
    onHeightChanged: Qt.callLater(list.follow, false)

    Column {
        anchors.centerIn: parent
        Reveal.shown: Player.loadingLyrics
        spacing: 14

        LoadingSpinner {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 36
            height: 36
            color: root.scheme.primary
            trackColor: Qt.rgba(1, 1, 1, 0.12)
        }
        StyledText {
            text: qsTr("Loading lyrics…")
            color: Qt.rgba(1, 1, 1, 0.7)
        }
    }

    EmptyState {
        anchors.centerIn: parent
        Reveal.shown: !Player.loadingLyrics && !Player.hasLyrics
        scheme: root.scheme
        symbol: "lyrics"
        title: qsTr("Lyrics Unavailable")
        description: Player.lyricsMessage.length > 0 ? qsTranslate("Errors", Player.lyricsMessage) : UiState.catchphrase
    }

    ListView {
        id: list
        objectName: "immersiveLyricsList"
        anchors.fill: parent
        Reveal.shown: !Player.loadingLyrics && Player.hasLyrics
        model: Player.lyrics
        spacing: 26
        topMargin: 30
        bottomMargin: 30
        leftMargin: 8
        rightMargin: 8
        // dragged past either end, it follows and springs back
        cacheBuffer: 1200
        // the fade hides lines scrolled past the edge, the clip keeps them
        // from taking clicks meant for the top bar
        clip: true

        OverscrollBounce { target: list }
        // a step moves every line at once; each then springs from where it
        // was to its new place, the ones nearest the sung line first, so the
        // column arrives as a wave rather than a block
        signal stepped(real delta)


        layer.enabled: true
        layer.textureSize: Qt.size(Math.ceil(width * (Settings.zoom > 0 ? Settings.zoom : 1) * (Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1)),
                                   Math.ceil(height * (Settings.zoom > 0 ? Settings.zoom : 1) * (Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1)))
        layer.smooth: true
        layer.effect: ShaderEffect {
            property variant source
            property real edge: 0.08
            fragmentShader: "qrc:/shaders/edge_fade.frag.qsb"
        }

        function follow(animated: bool) {
            const index = Player.activeLyricIndex
            if (index < 0) {
                return
            }
            const item = list.itemAtIndex(index)
            if (!item) {
                scroll.stop()
                list.positionViewAtIndex(index, ListView.Center)
                return
            }
            const target = Math.max(list.originY - list.topMargin,
                                    Math.min(item.y + item.height / 2 - list.height / 2,
                                             list.contentHeight + list.originY - list.height + list.bottomMargin))
            const delta = target - list.contentY
            scroll.stop()
            // with reduced motion the column scrolls there on a plain ease
            // out, every line together, rather than as a wave
            if (animated && Appearance.reduceMotion && !Appearance.performanceMode) {
                scroll.to = target
                scroll.start()
                return
            }
            list.contentY = target
            if (animated && !Appearance.reduceMotion) {
                list.stepped(delta)
            }
        }

        NumberAnimation {
            id: scroll
            target: list
            property: "contentY"
            duration: 420
            easing.type: Easing.OutCubic
        }

        Connections {
            target: Player
            function onActiveLyricIndexChanged() { list.follow(true) }
        }
        Component.onCompleted: Qt.callLater(list.follow, false)

        delegate: Item {
            id: line

            required property int index
            required property string words
            required property string romaji
            required property int startTimeMs
            readonly property bool active: !Player.lyricsSynchronized || Player.activeLyricIndex === index
            property bool highlighted: false

            width: list.width - list.leftMargin - list.rightMargin
            height: label.implicitHeight + (romajiLabel.visible ? romajiLabel.implicitHeight + 4 : 0) + 16

            property real lag: 0
            transform: Translate { y: line.lag }

            Connections {
                target: list
                function onStepped(delta: real) {
                    line.lag += delta
                    settle.restart()
                }
            }
            SequentialAnimation {
                id: settle
                // a gentle ripple: a short stagger and a small overshoot
                PauseAnimation { duration: Math.min(Math.abs(line.index - Player.activeLyricIndex), 8) * 16 }
                NumberAnimation { target: line; property: "lag"; to: 0; duration: 560; easing.type: Easing.OutBack; easing.overshoot: 0.6 }
            }

            // the sung line swells a touch, on a spring, or with reduced
            // motion on the plain ease out the column scrolls with
            property real springing: active ? 1 : 0.96
            property real eased: active ? 1 : 0.96
            scale: Appearance.reduceMotion ? eased : springing
            transformOrigin: Item.Left

            Behavior on springing {
                enabled: !Appearance.reduceMotion
                Bounce {}
            }
            Behavior on eased {
                enabled: Appearance.reduceMotion && !Appearance.performanceMode
                NumberAnimation { duration: 420; easing.type: Easing.OutCubic }
            }


            // no effect goes on the letters themselves: filtering a text
            // layer leaves a soft fringe on every glyph, which reads as
            // blurry text at any zoom. the label is painted straight into
            // the scene, so its edges stay crisp.
            // the sung line sits on a scalloped pill
            WavyPill {
                objectName: "lyricHighlight"
                anchors.fill: parent
                cornerRadius: 32
                color: Qt.rgba(1, 1, 1, line.active && Player.lyricsSynchronized ? 0.07 : 0)

                Behavior on color {
                    ColorAnimation { duration: Appearance.duration(320); easing.type: Easing.InOutQuad }
                }
            }

            Rectangle {
                anchors.fill: parent
                radius: 20
                color: Qt.rgba(1, 1, 1, line.highlighted ? 0.13 : 0)

                Behavior on color {
                    ColorAnimation { duration: Appearance.duration(180); easing.type: Easing.OutQuad }
                }
            }

            StyledText {
                id: label
                objectName: "lyricText"
                width: parent.width
                y: 8
                leftPadding: 24
                rightPadding: 24
                topPadding: 14
                bottomPadding: 14
                text: line.words.length > 0 ? (Settings.lyricsRomajiMode === "full" && line.romaji.length > 0 ? line.romaji : line.words) : "♪"
                wrapMode: Text.Wrap
                font.pixelSize: root.fontSize
                font.weight: Font.Bold
                color: "white"
                opacity: line.active ? 1 : 0.28

                Behavior on opacity {
                    NumberAnimation { duration: Appearance.duration(320); easing.type: Easing.InOutQuad }
                }
            }

            StyledText {
                id: romajiLabel
                anchors.top: label.bottom
                anchors.topMargin: -8
                width: parent.width
                leftPadding: 24
                rightPadding: 24
                visible: Settings.lyricsRomajiMode === "partial" && line.romaji.length > 0
                text: line.romaji
                wrapMode: Text.Wrap
                font.pixelSize: Math.round(root.fontSize * 0.53)
                color: Qt.rgba(1, 1, 1, line.active ? 0.72 : 0.28)
            }

            Timer {
                id: flash
                interval: 80
                onTriggered: line.highlighted = false
            }

            MouseArea {
                anchors.fill: parent
                enabled: Player.lyricsSynchronized
                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: {
                    line.highlighted = true
                    flash.restart()
                    Player.seekToLyricLine(line.index)
                }
            }
        }

        footer: StyledText {
            leftPadding: 18
            topPadding: 46
            text: qsTr("Lyrics provided by ") + Player.lyricsProvider
            font.pixelSize: Appearance.fontSize.smaller
            color: Qt.rgba(1, 1, 1, 0.4)
        }
    }
}

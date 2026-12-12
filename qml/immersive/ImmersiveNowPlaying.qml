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
import QtMultimedia
import QtQuick
import QtQuick.Effects
import Swiftify

// the immersive player's left side (FullscreenNowPlaying): the cover with its
// glow, inside the ring visualizer when that is on, then the song, the seek
// line in the cover's colour, the transport around a white play button, and
// the volume.
Item {
    id: root

    required property ImmersiveLayout layout
    property real metadataWidth: 300
    /// the panel is coming or going, so sizes ease rather than jump
    property bool animateLayout: false
    property MaterialScheme scheme: PlayerStyle.darkScheme
    property real controlsOpacity: 1
    readonly property real controlsShift: compactHorizontal ? 0 : Math.round((transport.implicitHeight + volume.implicitHeight + details.spacing * 2) / 2)

    readonly property bool showsVideo: Player.hasSong && Player.currentSong.isVideo
    readonly property bool showsRing: !showsVideo && Settings.visualizersEnabled && Settings.immersiveVisualizer && Settings.circularVisualizer
    /// round inside the ring, or round on its own with visualizers off
    readonly property bool roundCover: !showsVideo && (showsRing || ((!Settings.visualizersEnabled || !Settings.immersiveVisualizer) && Settings.roundArtwork))
    readonly property bool compactHorizontal: layout.contentHeight < 460
    property real artworkSize: compactHorizontal ? Math.min(240, Math.max(0, layout.contentHeight - 16), width * 0.36)
                                                 : layout.artworkSize
    readonly property real videoAspect: Player.videoAspectRatio > 0 ? Player.videoAspectRatio : (16 / 9)
    readonly property real stageSpacing: showsVideo ? 18 : layout.contentSpacing
    readonly property real detailsSpacing: compactHorizontal ? 8 : (showsVideo ? 10 : layout.contentSpacing)
    readonly property real maxVideoWidth: compactHorizontal ? Math.max(0, width * 0.5) : width
    readonly property real maxVideoHeight: compactHorizontal
        ? Math.max(0, (layout.contentHeight - 16) * 0.88)
        : Math.max(0, (layout.contentHeight - details.implicitHeight - stageSpacing) * 0.86)
    readonly property real videoWidth: {
        if (maxVideoWidth <= 0 || maxVideoHeight <= 0) {
            return 0
        }
        return maxVideoWidth / maxVideoHeight >= videoAspect ? maxVideoHeight * videoAspect : maxVideoWidth
    }
    readonly property real videoHeight: videoAspect > 0 ? videoWidth / videoAspect : 0
    readonly property real stageWidth: showsVideo ? videoWidth : artworkSize
    readonly property real stageHeight: showsVideo ? videoHeight : artworkSize
    readonly property real innerSize: showsRing ? artworkSize * ring.innerRadiusRatio : artworkSize
    readonly property real artworkRadius: showsVideo
        ? Math.max(16, Math.min(24, Math.min(videoWidth, videoHeight) * 0.045))
        : Math.max(18, innerSize * 0.055)
    /// the song the title and artist show, which over a crossfade changes
    /// once the old one has faded out
    property song shownSong

    Component.onCompleted: shownSong = Player.currentSong

    Connections {
        target: Player
        function onCurrentSongChanged() {
            if (Player.crossfadeMs > 0 && !Appearance.reduceMotion) {
                metadataFade.stop()
                metadataOut.duration = Player.crossfadeMs / 2
                metadataIn.duration = Player.crossfadeMs / 2
                metadataFade.restart()
            } else {
                metadataFade.stop()
                root.shownSong = Player.currentSong
            }
        }
    }

    SequentialAnimation {
        id: metadataFade
        NumberAnimation { id: metadataOut; target: metadata; property: "opacity"; to: 0; easing.type: Easing.InSine }
        ScriptAction { script: root.shownSong = Player.currentSong }
        NumberAnimation { id: metadataIn; target: metadata; property: "opacity"; to: 1; easing.type: Easing.OutSine }
        onStopped: {
            if (metadata.opacity < 1) {
                metadata.opacity = 1
                root.shownSong = Player.currentSong
            }
        }
    }

    component Time: StyledText {
        tabularNumbers: true
        font.pixelSize: Appearance.fontSize.smallest + 1
        font.weight: Font.Medium
        color: Qt.rgba(1, 1, 1, 0.78)
        style: Text.Raised
        styleColor: Qt.rgba(0, 0, 0, 0.45)
    }

    component Control: TransportButton {
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        scheme: root.scheme
        size: root.compactHorizontal || root.showsVideo ? 36 : 40
        iconSize: 24
        fillWhenToggled: false
        iconColor: toggled ? root.scheme.primary : "white"
        // a button with a shape has it for its state layer
        colBackgroundHover: hasShape ? "transparent" : Qt.rgba(1, 1, 1, 0.1)
        colBackgroundToggled: "transparent"
        colBackgroundToggledHover: hasShape ? "transparent" : Qt.rgba(1, 1, 1, 0.1)
    }

    Behavior on artworkSize {
        enabled: root.animateLayout
        ElementMove {}
    }

    implicitWidth: compactHorizontal ? stageWidth + 24 + Math.max(220, details.implicitWidth)
                                     : Math.max(stageWidth, metadataWidth, transport.implicitWidth)
    implicitHeight: content.implicitHeight

    Item {
        id: content
        width: root.width
        implicitHeight: root.compactHorizontal ? Math.max(root.stageHeight, details.implicitHeight)
                                                : root.stageHeight + root.stageSpacing + details.implicitHeight

        Item {
            id: artwork
            objectName: "immersiveArtwork"
            x: root.compactHorizontal ? 0 : (content.width - width) / 2
            y: root.compactHorizontal ? (content.height - height) / 2 : 0
            width: root.stageWidth
            height: root.stageHeight
            // a new song's cover pops in with a spring, or sweeps in over a crossfade
            transform: Scale {
                id: pop
                origin.x: artwork.width / 2
                origin.y: artwork.height / 2
            }

            Connections {
                target: Player
                function onCurrentSongChanged() {
                    if (!Appearance.performanceMode && Player.crossfadeMs === 0) {
                        popIn.restart()
                    }
                }
            }
            NumberAnimation {
                id: popIn
                target: pop
                properties: "xScale,yScale"
                from: 0.9
                to: 1
                duration: 640
                easing.type: Easing.OutBack
                easing.overshoot: 2
            }

            ArtworkGlow {
                anchors.centerIn: parent
                width: root.showsVideo ? root.videoWidth : root.innerSize
                height: root.showsVideo ? root.videoHeight : root.innerSize
                intensity: 0.42
                glowRadius: 44
                cornerRadius: root.artworkRadius
                circular: root.roundCover
                primary: PlayerStyle.primary
                secondary: PlayerStyle.secondary
            }

            SpectrumView {
                id: ring
                objectName: "immersiveRing"
                anchors.fill: parent
                Reveal.shown: root.showsRing
                kind: SpectrumView.Ring
                wave: Settings.visualizerShape === "wave"
                sensitivity: Settings.visualizerSensitivity
                active: Player.playing && root.showsRing
                // the bars rise from under the cover and are cut along its
                // squiggle line, so they start where the line is
                cutWaves: cover.showsSquiggle ? cover.squiggleWaves : 0
                cutRadius: cover.squiggleMiddle
                cutAmplitude: cover.squiggleAmplitude
                cutPhase: cover.squigglePhase
            }

            ArtworkImage {
                id: cover
                objectName: "immersiveCover"
                anchors.centerIn: parent
                width: root.innerSize
                height: root.innerSize
                visible: !root.showsVideo
                radius: root.artworkRadius
                circular: root.roundCover
                // its edge squiggles with the music, in the cover's colour
                squiggleFollowsPlayback: true
                squiggleColor: PlayerStyle.primary
                source: Player.currentSong.artworkUrl
                crossfade: true
                revealDuration: Player.crossfadeMs
            }

            Loader {
                id: videoFrame
                objectName: "immersiveVideoFrame"
                anchors.centerIn: parent
                width: root.videoWidth
                height: root.videoHeight
                active: root.showsVideo
                visible: root.showsVideo
                sourceComponent: Item {
                    id: videoHost

                    // thumbnail holds the frame's place until the first video frame arrives
                    ArtworkImage {
                        anchors.fill: parent
                        radius: root.artworkRadius
                        circular: false
                        borderWidth: 1.5
                        borderColor: Qt.rgba(1, 1, 1, 0.14)
                        source: Player.currentSong.artworkUrl
                        crossfade: true
                    }

                    Item {
                        id: videoSurface
                        objectName: "immersiveVideoSurface"
                        anchors.fill: parent
                        opacity: Player.videoReady ? 1 : 0
                        layer.enabled: opacity > 0
                        layer.smooth: true
                        layer.textureSize: Qt.size(
                            Math.max(1, Math.ceil(width * (Settings.zoom > 0 ? Settings.zoom : 1) * (Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1))),
                            Math.max(1, Math.ceil(height * (Settings.zoom > 0 ? Settings.zoom : 1) * (Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1))))
                        layer.effect: ShaderEffect {
                            property variant source
                            property size itemSize: Qt.size(videoSurface.width, videoSurface.height)
                            property real radius: root.artworkRadius
                            property real borderWidth: 1.5
                            property color borderColor: Qt.rgba(1, 1, 1, 0.14)
                            property size uvScale: Qt.size(1, 1)
                            property point uvOffset: Qt.point(0, 0)
                            property real waviness: 0
                            property real wavelength: 22
                            property real phase: 0
                            property real ringWaves: 0
                            property real ringAmplitude: 0
                            property real ringThickness: 0
                            property real ringPhase: 0
                            property color ringColor: "transparent"
                            property real reveal: 1
                            fragmentShader: "qrc:/shaders/rounded_image.frag.qsb"
                        }

                        Behavior on opacity {
                            NumberAnimation { duration: Appearance.duration(180); easing.type: Easing.OutCubic }
                        }

                        VideoOutput {
                            id: videoOutput
                            objectName: "immersiveVideoOutput"
                            anchors.fill: parent
                            fillMode: VideoOutput.PreserveAspectCrop
                            Component.onCompleted: Player.attachVideoOutput(videoOutput)
                            Component.onDestruction: Player.detachVideoOutput(videoOutput)
                        }
                    }
                }
            }

            Toast {
                id: phrasePill
                anchors.centerIn: parent
            }

            TapHandler {
                acceptedButtons: Qt.LeftButton
                acceptedModifiers: Qt.AltModifier
                onTapped: phrasePill.show(UiState.catchphrase)
            }
        }

        Column {
            id: details
            objectName: "immersiveDetails"
            x: root.compactHorizontal ? root.stageWidth + 24 : 0
            y: root.compactHorizontal ? (content.height - height) / 2 : root.stageHeight + root.stageSpacing
            width: root.compactHorizontal ? Math.max(0, content.width - x) : content.width
            spacing: root.detailsSpacing

            Column {
                id: metadata
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(root.metadataWidth, details.width)
                spacing: root.compactHorizontal || root.showsVideo ? 2 : 5

                layer.enabled: true
                layer.textureSize: Qt.size(Math.ceil(width * (Settings.zoom > 0 ? Settings.zoom : 1) * (Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1)),
                                           Math.ceil(height * (Settings.zoom > 0 ? Settings.zoom : 1) * (Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1)))
                layer.smooth: true
                layer.effect: MultiEffect {
                    shadowEnabled: true
                    shadowColor: PlayerStyle.primary
                    shadowOpacity: 0.12
                    shadowBlur: 1
                    blurMax: 18
                    shadowHorizontalOffset: 0
                    shadowVerticalOffset: 0
                }

                ScrollingText {
                    objectName: "immersiveTitle"
                    width: parent.width
                    height: root.compactHorizontal ? 52 : (root.showsVideo ? 36 : root.layout.titleHeight)
                    text: root.shownSong.name
                    horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: root.compactHorizontal ? 24 : (root.showsVideo ? 22 : root.layout.titleFontSize)
                    font.weight: Font.Bold
                    color: "white"
                    rounded: true
                    animateChange: !metadataFade.running
                }

                Item {
                    id: artistLine
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width
                    implicitHeight: Math.max(artistText.implicitHeight, more.height, 28)

                    ScrollingText {
                        id: artistText
                        objectName: "immersiveArtist"
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth + 1, parent.width - (more.width + 6) * 2)
                        text: root.shownSong.artists
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: Appearance.fontSize.larger
                        font.weight: Font.Medium
                        color: Qt.rgba(1, 1, 1, 0.62)
                        animateChange: !metadataFade.running
                    }

                    IconButton {
                        id: more
                        objectName: "immersiveMoreButton"
                        anchors.left: artistText.right
                        anchors.leftMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        scheme: root.scheme
                        symbol: "more_horiz"
                        size: 28
                        iconSize: 20
                        iconColor: Qt.rgba(1, 1, 1, 0.62)
                        colBackgroundHover: Qt.rgba(1, 1, 1, 0.1)
                        tooltip: qsTr("More")
                        onClicked: SongMenus.openAt(Player.currentSong, false, more)
                        opacity: root.controlsOpacity
                        enabled: root.controlsOpacity > 0
                    }
                }

                ScrollingText {
                    width: parent.width
                    visible: root.shownSong.albumName.length > 0
                    text: root.shownSong.albumName
                    horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: Appearance.fontSize.smallie
                    color: Qt.rgba(1, 1, 1, 0.4)
                    animateChange: !metadataFade.running
                }
            }

            Item {
                id: progress
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(details.width, root.compactHorizontal ? details.width : Math.max(360, Math.min(root.stageWidth, 560) + 40))
                height: 18


                Time {
                    id: elapsed
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: 42
                    horizontalAlignment: Text.AlignRight
                    text: Format.playbackTime(seek.displayPositionMs)
                }
                SeekBar {
                    id: seek
                    objectName: "immersiveSeek"
                    anchors.left: elapsed.right
                    anchors.leftMargin: 12
                    anchors.right: remainingTime.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    height: 18
                    scheme: root.scheme
                    followsCrossfade: true
                    activeColor: PlayerStyle.primary
                    trackColor: Qt.rgba(1, 1, 1, 0.2)
                }
                Time {
                    id: remainingTime
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 48
                    text: "−" + Format.playbackTime(Math.max(seek.durationMs - seek.displayPositionMs, 0))
                }
            }

            Row {
                id: transport
                objectName: "immersiveTransport"
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: root.compactHorizontal ? Math.max(8, Math.min(28, (details.width - 196) / 4)) : 28
                opacity: root.controlsOpacity
                enabled: root.controlsOpacity > 0


                Control {
                    effect: TransportButton.Bounce
                    symbol: "shuffle"
                    toggledShape: "clover4"
                    toggled: Player.shuffle
                    enabled: Player.hasSong
                    tooltip: qsTr("Shuffle")
                    onClicked: Player.toggleShuffle()
                    onSecondaryClicked: Player.reshuffle()
                }
                Control {
                    effect: TransportButton.NudgeLeft
                    symbol: "skip_previous"
                    hoverShape: "arrow"
                    hoverAngle: -90
                    iconSize: 30
                    alwaysFilled: true
                    enabled: Player.canSkipBackward
                    tooltip: qsTr("Previous song")
                    onClicked: Player.skipBackward()
                }

                // play is the soft cookie that springs into a turning scalloped
                // one while music plays, in white here
                Item {
                    anchors.verticalCenter: parent.verticalCenter
                    width: root.compactHorizontal || root.showsVideo ? 48 : 60
                    height: width

                    SoftShadow {
                        anchors.fill: parent
                        anchors.margins: 2
                        radius: width / 2
                        blur: 15
                        color: Qt.rgba(PlayerStyle.primary.r, PlayerStyle.primary.g, PlayerStyle.primary.b, 0.34)
                    }
                    PlayButton {
                        anchors.fill: parent
                        enabled: Player.hasSong
                        color: "white"
                        hoverColor: "#ececec"
                        iconColor: "black"
                        iconSize: root.showsVideo ? 28 : 32
                        onClicked: Player.togglePlayback()
                    }
                }

                Control {
                    effect: TransportButton.NudgeRight
                    symbol: "skip_next"
                    hoverShape: "arrow"
                    hoverAngle: 90
                    iconSize: 30
                    alwaysFilled: true
                    enabled: Player.canSkipForward
                    tooltip: qsTr("Next song")
                    onClicked: Player.skipForward()
                }
                Control {
                    effect: TransportButton.Bounce
                    symbol: Player.repeatMode === Player.RepeatMode.One ? "repeat_one" : "repeat"
                    toggledShape: Player.repeatMode === Player.RepeatMode.One ? "cookie4" : "cookie6"
                    toggled: Player.repeatMode !== Player.RepeatMode.Off
                    enabled: Player.hasSong
                    tooltip: Player.repeatMode === Player.RepeatMode.One ? qsTr("Repeat song") : (Player.repeatMode === Player.RepeatMode.All ? qsTr("Repeat queue") : qsTr("Repeat off"))
                    onClicked: Player.cycleRepeatMode()
                }
            }

            // the speaker mutes; the slider is locked while the sleep timer fades
            Row {
                id: volume
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.horizontalCenterOffset: -muteButton.width / 2
                spacing: 10
                opacity: root.controlsOpacity
                enabled: root.controlsOpacity > 0

                IconButton {
                    id: muteButton
                    anchors.verticalCenter: parent.verticalCenter
                    scheme: root.scheme
                    symbol: Player.volume <= 0.01 ? "volume_off" : (Player.volume <= 0.5 ? "volume_down" : "volume_up")
                    size: 30
                    iconSize: 20
                    iconColor: Qt.rgba(1, 1, 1, 0.78)
                    colBackgroundHover: Qt.rgba(1, 1, 1, 0.1)
                    tooltip: Player.volume <= 0.01 ? qsTr("Unmute") : qsTr("Mute")
                    onClicked: Player.toggleMute()
                }
                StyledSlider {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(0, Math.min(Math.max(0, progress.width - 40), 300) - muteButton.width)
                    scheme: root.scheme
                    trackThickness: 8
                    handleLength: 20
                    showStopIndicator: false
                    showValueTip: true
                    activeColor: "white"
                    inactiveColor: Qt.rgba(1, 1, 1, 0.2)
                    enabled: !Player.volumeManagedBySleepTimer
                    value: Player.volume
                    onMoved: Player.setVolume(value)
                }
            }
        }
    }
}

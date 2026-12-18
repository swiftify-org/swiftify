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
import Swiftify

// Video stage shown in ImmersiveNowPlaying when SWIFTIFY_LOCAL_VIDEO is enabled.
// Kept in its own file so builds without Qt Multimedia never import it.
Item {
    id: videoHost

    property real artworkRadius: 18

    // thumbnail holds the frame's place until the first video frame arrives
    ArtworkImage {
        anchors.fill: parent
        radius: videoHost.artworkRadius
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
            property real radius: videoHost.artworkRadius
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

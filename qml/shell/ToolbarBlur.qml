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

Item {
    id: root

    required property Item backdrop
    property Flickable page: null
    property color ground: Appearance.colors.layer1
    property real blurRadius: 12

    readonly property real scrolled: page ? page.contentY - page.originY + page.topMargin : 0
    readonly property size textureSize: Qt.size(Math.max(1, Math.ceil(width / 2)), Math.max(1, Math.ceil(height / 2)))

    height: Appearance.sizes.topBarHeight + 56
    opacity: Math.max(0, Math.min(1, scrolled / 32))
    visible: opacity > 0

    function tint(depth: real): color {
        const eased = depth * depth * depth * (depth * (depth * 6 - 15) + 10)
        return Qt.alpha(ground, 0.7 * (1 - eased))
    }

    component Pass: ShaderEffect {
        property variant source
        property vector2d texelStep
        property real sigma: root.blurRadius / 2
        property color ground: root.ground
        property real composite: 0

        fragmentShader: "qrc:/shaders/progressive_blur.frag.qsb"
    }

    Item {
        anchors.fill: parent
        visible: !Appearance.performanceMode

        ShaderEffectSource {
            id: captured
            anchors.fill: parent
            sourceItem: root.backdrop
            sourceRect: Qt.rect(0, 0, root.width, root.height)
            textureSize: root.textureSize
            live: root.visible
            visible: false
            smooth: true
        }

        Pass {
            id: across
            anchors.fill: parent
            source: captured
            texelStep: Qt.vector2d(1 / root.textureSize.width, 0)
        }

        ShaderEffectSource {
            id: acrossTexture
            anchors.fill: parent
            sourceItem: across
            hideSource: true
            textureSize: root.textureSize
            visible: false
            smooth: true
        }

        Pass {
            anchors.fill: parent
            source: acrossTexture
            texelStep: Qt.vector2d(0, 1 / root.textureSize.height)
            composite: 1
        }
    }

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: root.tint(0) }
            GradientStop { position: 0.15; color: root.tint(0.15) }
            GradientStop { position: 0.3; color: root.tint(0.3) }
            GradientStop { position: 0.4; color: root.tint(0.4) }
            GradientStop { position: 0.5; color: root.tint(0.5) }
            GradientStop { position: 0.6; color: root.tint(0.6) }
            GradientStop { position: 0.7; color: root.tint(0.7) }
            GradientStop { position: 0.8; color: root.tint(0.8) }
            GradientStop { position: 0.9; color: root.tint(0.9) }
            GradientStop { position: 1; color: root.tint(1) }
        }
    }
}

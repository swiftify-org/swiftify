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

// Material 3 / Android-style overscroll stretch: keeps a Flickable anchored at
// its bounds, follows pulls past either end 1:1, and snaps back immediately on
// release or absorbs fling impacts in one smooth continuous motion.
QtObject {
    id: root

    required property Flickable target
    /// maximum scale increase (0.07 = up to 7% stretch at large pulls)
    property real maxStretch: 0.07
    /// overshoot pixels that reach half of maxStretch (Qt already halves drag overshoot)
    property real softness: 95
    readonly property bool active: !Appearance.reduceMotion

    property real xAmount: 0
    property real yAmount: 0
    property int xEdge: -1
    property int yEdge: -1
    property real lastXVelocity: 0
    property real lastYVelocity: 0
    property bool xFlickActive: false
    property bool yFlickActive: false
    property bool xSuppressNextFlick: false
    property bool ySuppressNextFlick: false

    function stretchFor(overshoot: real): real {
        if (!active || overshoot === 0) {
            return 0
        }
        const distance = Math.abs(overshoot)
        return maxStretch * (distance / (distance + softness))
    }

    function impactFor(speed: real): real {
        if (!active || speed <= 120) {
            return 0
        }
        return maxStretch * 0.85 * (speed / (speed + 2000))
    }

    function releaseDurationFor(amount: real): int {
        const ratio = Math.min(1, Math.max(0, amount / Math.max(maxStretch, 0.001)))
        return Math.round(160 + 100 * ratio)
    }

    function stopX() {
        xRelease.stop()
        xImpact.stop()
    }

    function stopY() {
        yRelease.stop()
        yImpact.stop()
    }

    function releaseX() {
        xImpact.stop()
        if (xAmount <= 0) {
            xAmount = 0
            return
        }
        xRelease.duration = releaseDurationFor(xAmount)
        xRelease.restart()
    }

    function releaseY() {
        yImpact.stop()
        if (yAmount <= 0) {
            yAmount = 0
            return
        }
        yRelease.duration = releaseDurationFor(yAmount)
        yRelease.restart()
    }

    function snapOutOfOvershootX() {
        if (!target) {
            return
        }
        xFlickActive = false
        lastXVelocity = 0
        target.cancelFlick()
        target.returnToBounds()
        if (xAmount > 0 && !xRelease.running) {
            releaseX()
        }
    }

    function snapOutOfOvershootY() {
        if (!target) {
            return
        }
        yFlickActive = false
        lastYVelocity = 0
        target.cancelFlick()
        target.returnToBounds()
        if (yAmount > 0 && !yRelease.running) {
            releaseY()
        }
    }

    function impactX(edge: int, speed: real) {
        if (!active) {
            return
        }
        const peak = impactFor(speed)
        if (peak <= 0.002) {
            return
        }
        stopX()
        xEdge = edge
        xImpactIn.to = Math.max(xAmount, peak)
        xImpactOut.duration = releaseDurationFor(xImpactIn.to)
        xImpact.restart()
    }

    function impactY(edge: int, speed: real) {
        if (!active) {
            return
        }
        const peak = impactFor(speed)
        if (peak <= 0.002) {
            return
        }
        stopY()
        yEdge = edge
        yImpactIn.to = Math.max(yAmount, peak)
        yImpactOut.duration = releaseDurationFor(yImpactIn.to)
        yImpact.restart()
    }

    function applyBounds() {
        if (!target) {
            return
        }
        // DragOverBounds prevents flicks from coasting invisibly past the edge
        // before rebounding; StopAtBounds keeps contentItem anchored at the edge.
        target.boundsBehavior = active ? Flickable.DragOverBounds : Flickable.StopAtBounds
        target.boundsMovement = Flickable.StopAtBounds
        target.rebound = active ? instantRebound : null
        if (!active) {
            stopX()
            stopY()
            xAmount = 0
            yAmount = 0
        }
    }

    // Short asynchronous rebound so Qt clears overshoot and fixingUp on the
    // next frame instead of holding overshoot for its 400ms default fixup
    // (duration: 0 would complete synchronously inside startTransition before
    // fixup sets movementStarting/fixingUp).
    readonly property Transition instantRebound: Transition {
        PauseAnimation { duration: 1 }
    }

    readonly property NumberAnimation xRelease: NumberAnimation {
        target: root
        property: "xAmount"
        to: 0
        duration: 210
        easing.type: Easing.OutCubic
    }

    readonly property NumberAnimation yRelease: NumberAnimation {
        target: root
        property: "yAmount"
        to: 0
        duration: 210
        easing.type: Easing.OutCubic
    }

    readonly property SequentialAnimation xImpact: SequentialAnimation {
        NumberAnimation {
            id: xImpactIn
            target: root
            property: "xAmount"
            duration: 75
            easing.type: Easing.OutQuad
        }
        NumberAnimation {
            id: xImpactOut
            target: root
            property: "xAmount"
            to: 0
            duration: 210
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.2, 0.0, 0.2, 1.0, 1, 1]
        }
    }

    readonly property SequentialAnimation yImpact: SequentialAnimation {
        NumberAnimation {
            id: yImpactIn
            target: root
            property: "yAmount"
            duration: 75
            easing.type: Easing.OutQuad
        }
        NumberAnimation {
            id: yImpactOut
            target: root
            property: "yAmount"
            to: 0
            duration: 210
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.2, 0.0, 0.2, 1.0, 1, 1]
        }
    }

    readonly property Connections watcher: Connections {
        target: root.target

        function onHorizontalOvershootChanged() {
            if (!root.active || !root.target || !root.target.draggingHorizontally) {
                return
            }
            const overshoot = root.target.horizontalOvershoot
            root.stopX()
            if (overshoot !== 0) {
                root.xEdge = overshoot < 0 ? -1 : 1
                root.xAmount = root.stretchFor(overshoot)
            } else {
                root.xAmount = 0
            }
        }

        function onDraggingHorizontallyChanged() {
            if (!root.active || !root.target) {
                return
            }
            if (root.target.draggingHorizontally) {
                root.xFlickActive = false
                root.xSuppressNextFlick = false
                root.lastXVelocity = 0
                if (root.target.horizontalOvershoot !== 0) {
                    root.stopX()
                    root.xEdge = root.target.horizontalOvershoot < 0 ? -1 : 1
                    root.xAmount = root.stretchFor(root.target.horizontalOvershoot)
                } else if (root.xImpact.running) {
                    root.releaseX()
                }
            } else if (root.target.horizontalOvershoot !== 0) {
                // handleReleaseEvent() emits draggingEnding() BEFORE calling
                // flickX(). Flag the imminent ghost flick so onFlickingHorizontallyChanged
                // cancels it even after stopTransition() resets overshoot to 0.
                root.xSuppressNextFlick = true
                root.snapOutOfOvershootX()
                Qt.callLater(() => { root.xSuppressNextFlick = false })
            } else if (root.xAmount > 0 && !root.xImpact.running && !root.xRelease.running) {
                root.releaseX()
            }
        }

        function onFlickingHorizontallyChanged() {
            if (!root.target) {
                return
            }
            if (root.target.flickingHorizontally) {
                if (root.active && (root.xSuppressNextFlick || root.target.horizontalOvershoot !== 0)) {
                    root.xSuppressNextFlick = false
                    root.snapOutOfOvershootX()
                    return
                }
                root.xFlickActive = true
            } else {
                Qt.callLater(() => {
                    if (!root.target || !root.target.flickingHorizontally) {
                        root.xFlickActive = false
                        root.lastXVelocity = 0
                    }
                })
            }
        }

        function onHorizontalVelocityChanged() {
            if (!root.target) {
                return
            }
            if (root.target.flickingHorizontally && !root.target.draggingHorizontally && root.target.horizontalVelocity !== 0) {
                root.lastXVelocity = root.target.horizontalVelocity
            }
        }

        function onAtXBeginningChanged() {
            if (!root.active || !root.target || !root.target.atXBeginning) {
                return
            }
            if (root.xFlickActive && !root.target.draggingHorizontally && root.lastXVelocity < -120) {
                const speed = -root.lastXVelocity
                root.xFlickActive = false
                root.lastXVelocity = 0
                root.impactX(-1, speed)
            }
        }

        function onAtXEndChanged() {
            if (!root.active || !root.target || !root.target.atXEnd) {
                return
            }
            if (root.xFlickActive && !root.target.draggingHorizontally && root.lastXVelocity > 120) {
                const speed = root.lastXVelocity
                root.xFlickActive = false
                root.lastXVelocity = 0
                root.impactX(1, speed)
            }
        }

        function onVerticalOvershootChanged() {
            if (!root.active || !root.target || !root.target.draggingVertically) {
                return
            }
            const overshoot = root.target.verticalOvershoot
            root.stopY()
            if (overshoot !== 0) {
                root.yEdge = overshoot < 0 ? -1 : 1
                root.yAmount = root.stretchFor(overshoot)
            } else {
                root.yAmount = 0
            }
        }

        function onDraggingVerticallyChanged() {
            if (!root.active || !root.target) {
                return
            }
            if (root.target.draggingVertically) {
                root.yFlickActive = false
                root.ySuppressNextFlick = false
                root.lastYVelocity = 0
                if (root.target.verticalOvershoot !== 0) {
                    root.stopY()
                    root.yEdge = root.target.verticalOvershoot < 0 ? -1 : 1
                    root.yAmount = root.stretchFor(root.target.verticalOvershoot)
                } else if (root.yImpact.running) {
                    root.releaseY()
                }
            } else if (root.target.verticalOvershoot !== 0) {
                // handleReleaseEvent() emits draggingEnding() BEFORE calling
                // flickY(). Flag the imminent ghost flick so onFlickingVerticallyChanged
                // cancels it even after stopTransition() resets overshoot to 0.
                root.ySuppressNextFlick = true
                root.snapOutOfOvershootY()
                Qt.callLater(() => { root.ySuppressNextFlick = false })
            } else if (root.yAmount > 0 && !root.yImpact.running && !root.yRelease.running) {
                root.releaseY()
            }
        }

        function onFlickingVerticallyChanged() {
            if (!root.target) {
                return
            }
            if (root.target.flickingVertically) {
                if (root.active && (root.ySuppressNextFlick || root.target.verticalOvershoot !== 0)) {
                    root.ySuppressNextFlick = false
                    root.snapOutOfOvershootY()
                    return
                }
                root.yFlickActive = true
            } else {
                Qt.callLater(() => {
                    if (!root.target || !root.target.flickingVertically) {
                        root.yFlickActive = false
                        root.lastYVelocity = 0
                    }
                })
            }
        }

        function onVerticalVelocityChanged() {
            if (!root.target) {
                return
            }
            if (root.target.flickingVertically && !root.target.draggingVertically && root.target.verticalVelocity !== 0) {
                root.lastYVelocity = root.target.verticalVelocity
            }
        }

        function onAtYBeginningChanged() {
            if (!root.active || !root.target || !root.target.atYBeginning) {
                return
            }
            if (root.yFlickActive && !root.target.draggingVertically && root.lastYVelocity < -120) {
                const speed = -root.lastYVelocity
                root.yFlickActive = false
                root.lastYVelocity = 0
                root.impactY(-1, speed)
            }
        }

        function onAtYEndChanged() {
            if (!root.active || !root.target || !root.target.atYEnd) {
                return
            }
            if (root.yFlickActive && !root.target.draggingVertically && root.lastYVelocity > 120) {
                const speed = root.lastYVelocity
                root.yFlickActive = false
                root.lastYVelocity = 0
                root.impactY(1, speed)
            }
        }
    }

    readonly property Scale stretchTransform: Scale {
        origin.x: !root.target ? 0 : (root.xEdge < 0 ? root.target.contentX : root.target.contentX + root.target.width)
        origin.y: !root.target ? 0 : (root.yEdge < 0 ? root.target.contentY : root.target.contentY + root.target.height)
        xScale: 1 + root.xAmount
        yScale: 1 + root.yAmount
    }

    onActiveChanged: applyBounds()

    Component.onCompleted: {
        applyBounds()
        if (target && target.contentItem) {
            target.contentItem.transform.push(stretchTransform)
        }
    }

    Component.onDestruction: {
        if (target && target.rebound === instantRebound) {
            target.rebound = null
        }
    }
}

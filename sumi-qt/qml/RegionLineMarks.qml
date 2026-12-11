import QtQuick
import Sumi

// Uneven Paper Patch (docs/agent/ruling-regions.md): while the region panel's Mark Lines is on, a strip along
//  the selected patch's left edge (tilted with it) where the user puts one dot per printed line.  A tap on
//  the strip adds a mark there, a drag moves a mark, a tap on a mark removes it.  The core draws the lines
//  live: a drag previews each step and is one undo step when it ends; an add or a remove is one step.
//  Positions go to the core as fractions down the edge, which a change of marks never moves.
Item {
    id: strip

    required property SumiCanvas canvas
    property bool active: false

    visible: active && canvas.regionSelected

    readonly property point edgeTop: canvas.regionEdgeTop
    readonly property point edgeBottom: canvas.regionEdgeBottom
    readonly property real edgeLength: Math.max(1, Math.hypot(edgeBottom.x - edgeTop.x, edgeBottom.y - edgeTop.y))
    // the strip's own y runs down the edge; level, the edge points straight down (angle 0)
    readonly property real edgeAngle: Math.atan2(edgeBottom.y - edgeTop.y, edgeBottom.x - edgeTop.x) * 180 / Math.PI - 90

    // centred on the edge, so half of it lies outside the patch, over the page margin rather than the ink
    x: edgeTop.x - width / 2
    y: edgeTop.y
    width: Tokens.regionMarkStripWidth
    height: edgeLength
    transform: Rotation { origin.x: strip.width / 2; origin.y: 0; angle: strip.edgeAngle }

    // the marks as shown: the core's, or the drag's own list while one is under way
    property var dragMarks: null
    readonly property var marks: dragMarks !== null ? dragMarks : canvas.regionMarks

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: Tokens.regionMarkStrip
    }

    // every line, filled gaps included: a tick on the edge
    Repeater {
        model: strip.canvas.regionLines
        Rectangle {
            required property var modelData
            x: (strip.width - width) / 2
            y: modelData * strip.height - height / 2
            width: Tokens.regionLineTickLength
            height: Tokens.regionLineTickWidth
            radius: height / 2
            color: Tokens.regionLineTick
        }
    }

    // the user's marks: dots
    Repeater {
        model: strip.marks
        Rectangle {
            required property var modelData
            x: (strip.width - width) / 2
            y: modelData * strip.height - height / 2
            width: Tokens.regionMarkSize
            height: width
            radius: width / 2
            color: Tokens.regionMark
            border.color: Tokens.regionMarkOutline
            border.width: 2
        }
    }

    MouseArea {
        anchors.fill: parent
        property int pressedMark: -1
        property real pressY: 0
        property bool dragging: false
        property var startMarks: []

        function fractionAt(localY) { return Math.max(0, Math.min(1, localY / strip.height)) }
        function nearestMark(localY) {
            let best = -1
            let bestDistance = Tokens.regionMarkHitRadius
            const current = strip.canvas.regionMarks
            for (let i = 0; i < current.length; ++i) {
                const distance = Math.abs(current[i] * strip.height - localY)
                if (distance <= bestDistance) {
                    best = i
                    bestDistance = distance
                }
            }
            return best
        }

        onPressed: mouse => {
            startMarks = strip.canvas.regionMarks.slice()
            pressedMark = nearestMark(mouse.y)
            pressY = mouse.y
            dragging = false
        }
        onPositionChanged: mouse => {
            if (pressedMark < 0)
                return
            if (!dragging && Math.abs(mouse.y - pressY) < Tokens.regionMarkDragThreshold)
                return
            dragging = true
            const moved = startMarks.slice()
            moved[pressedMark] = fractionAt(mouse.y)
            strip.dragMarks = moved
            strip.canvas.previewRegionMarks(moved)
        }
        onReleased: mouse => {
            if (dragging) {
                strip.canvas.endRegionMarks()
            } else if (pressedMark >= 0) {
                const kept = startMarks.slice()
                kept.splice(pressedMark, 1)
                strip.canvas.setRegionMarks(kept)
            } else {
                strip.canvas.setRegionMarks(startMarks.concat([fractionAt(mouse.y)]))
            }
            strip.dragMarks = null
            dragging = false
            pressedMark = -1
        }
        onCanceled: {
            if (dragging)
                strip.canvas.endRegionMarks()
            strip.dragMarks = null
            dragging = false
            pressedMark = -1
        }
    }
}

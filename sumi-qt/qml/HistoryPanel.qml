import QtQuick
import QtQuick.Window
import Sumi

// The History panel: ugui's ButtonDragTimeline (docs/agent/history-panel.md) as connected toolbars stacked
//  under the floating toolbar.  Two lanes, each a ruler of ticks - one per undo step - sliding under a fixed
//  mark at the centre: Undo / Redo on top, Select recent below.  The lane the pointer is in decides what a
//  step does, and the first step that lands locks it.  It lasts exactly one press on Undo or Redo
//  (FloatingToolbar: a drag or a long press opens it; a right press opens it locked to Select recent); a
//  plain tap on those buttons stays a single undo or redo.
// Every step goes through the same MainWindow functions as the ugui panel (historyStep, recentSelectStep),
//  so the document follows the drag live, and the release leaves it where the drag put it.
// Drag right undoes, left redoes: what is under the finger is the tape, not the playhead.
Item {
    id: historyPanel

    required property SumiCanvas canvas
    // a stacked toolbar is as wide as the one it sits on
    property real minimumWidth: 0

    readonly property int laneHistory: 0
    readonly property int laneSelect: 1

    property bool open: false
    property int lane: laneHistory
    property bool laneLocked: false
    property bool dragMoved: false      // a step landed or was refused: the press was a scrub, not a tap
    property bool showHint: false       // until the first step that lands (historyHintDone)
    property bool hintUsed: false       // ... which retires it when the gesture ends, not mid-drag
    property real previousX: 0          // scene x the next step is counted from
    property int edgeDirection: 0       // the auto-repeat while held against the window's edge

    implicitWidth: column.width
    implicitHeight: column.height
    opacity: open ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }

    function laneItem(laneIndex) { return laneIndex === laneSelect ? selectLane : historyLane }

    // a press on Undo or Redo became a scrub: size the rulers to the history once (they must not move for
    //  the rest of the gesture, since they are what is dragged)
    function begin(scenePos, selectLocked) {
        if (open || !canvas.ready)
            return
        historyLane.offset = 0
        historyLane.stepsBack = canvas.historyStepsBack()
        historyLane.stepsForward = canvas.historyStepsForward()
        // the select lane walks the same history backwards, so at most as far back as there are undo steps
        //  (an upper bound: a step that added no strokes is skipped), and nothing is selected yet to give back
        selectLane.offset = 0
        selectLane.stepsBack = historyLane.stepsBack
        selectLane.stepsForward = 0
        lane = selectLocked ? laneSelect : laneHistory
        laneLocked = selectLocked
        dragMoved = false
        hintUsed = false
        showHint = canvas.configInt("historyHintDone", 0) === 0
        previousX = scenePos.x
        endTicked = 0
        open = true
    }

    function move(scenePos) {
        if (!open)
            return
        // nothing happens until the pointer is inside the lanes: the press starts on the button above them,
        //  and the sideways part of the way down would otherwise lock whichever lane it crossed
        if (!laneLocked) {
            const local = lanes.mapFromItem(null, scenePos.x, scenePos.y)
            if (local.y < 0 || local.y > lanes.height) {
                previousX = scenePos.x
                return
            }
            lane = local.y > lanes.height / 2 ? laneSelect : laneHistory
        }
        const ticks = Math.trunc((scenePos.x - previousX) / Tokens.historyTickSpacing)
        if (ticks !== 0) {
            dragMoved = true
            laneLocked = true   // scrubbing sideways drifts vertically too
            previousX += ticks * Tokens.historyTickSpacing
            applySteps(-ticks)
        }
        updateEdgeRepeat(scenePos.x)
    }

    property int endTicked: 0   // which end (the sign of the refused steps) already ticked this gesture

    function end() {
        if (!open)
            return
        edgeDirection = 0
        edgeRepeat.stop()
        if (lane === laneSelect && dragMoved)
            canvas.recentSelectStep(0)   // the selection's popup, as ugui on release
        if (hintUsed && showHint)
            canvas.setConfigInt("historyHintDone", 1)
        open = false
    }

    // returns the part of delta that could not be applied; being refused pins where that end really is
    function applySteps(delta) {
        const target = laneItem(lane)
        const rejected = lane === laneSelect ? canvas.recentSelectStep(delta) : canvas.historyStep(delta)
        target.offset += delta - rejected
        // one tick on reaching the end of the history (each end once until a step lands again)
        if (rejected !== 0 && Math.sign(rejected) !== endTicked) {
            endTicked = Math.sign(rejected)
            Haptics.tick("history end")
        }
        else if (delta !== rejected)
            endTicked = 0
        if (showHint && delta !== rejected)
            hintUsed = true
        if (rejected > 0)
            target.stepsForward = target.offset
        else if (rejected < 0)
            target.stepsBack = -target.offset
        return rejected
    }

    // held against the window's edge the gesture keeps stepping: a ruler runs out of screen
    function updateEdgeRepeat(sceneX) {
        const windowWidth = historyPanel.Window.width
        let direction = 0
        if (laneLocked && windowWidth > 0) {
            if (sceneX > windowWidth - Tokens.historyEdgeSize)
                direction = -1   // pushing right, into the past
            else if (sceneX < Tokens.historyEdgeSize)
                direction = 1
        }
        if (direction === edgeDirection)
            return
        edgeDirection = direction
        if (direction !== 0)
            edgeRepeat.restart()
        else
            edgeRepeat.stop()
    }

    Timer {
        id: edgeRepeat
        interval: Tokens.historyEdgeRepeatMs
        repeat: true
        // stops at the end of the history rather than ticking against it
        onTriggered: if (!historyPanel.open || historyPanel.edgeDirection === 0
                || historyPanel.applySteps(historyPanel.edgeDirection) !== 0) stop()
    }

    // one lane: a toolbar holding a ruler.  Armed (the lane a drag acts in) it takes the "where you are"
    //  container and its name is bold; the other stays legible at historyIdleLaneOpacity
    component Lane: ToolbarSegment {
        id: laneSurface

        property string label: ""
        property bool armed: false
        property bool countsSelected: false   // the select lane counts strokes taken, unsigned
        property int offset: 0                // steps from the press; negative is into the past
        property int stepsBack: -1            // steps available behind the press, -1 until known
        property int stepsForward: -1
        property real shownOffset: offset
        Behavior on shownOffset { NumberAnimation { duration: Tokens.historyScrollDuration; easing.type: Easing.OutCubic } }

        containerColor: armed ? Tokens.historyLaneArmed : Tokens.toolbarContainer
        readonly property color contentColor: armed ? Tokens.textOnHistoryLaneArmed : Tokens.historyLaneContent

        Item {
            id: ruler
            implicitWidth: laneSurface.minimumWidth - 2 * (Tokens.toolbarPaddingH + Tokens.historyLanePaddingH)
            implicitHeight: Tokens.historyLaneHeight - 2 * Tokens.toolbarPaddingV
            clip: true
            opacity: laneSurface.armed ? 1 : Tokens.historyIdleLaneOpacity
            Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }

            readonly property real centerX: width / 2
            readonly property real tickBaseline: height - Tokens.historyTickBaseline
            // the ticks that exist (the history is finite) and could be on screen
            readonly property int halfTicks: Math.ceil(centerX / Tokens.historyTickSpacing) + 1
            readonly property int firstStep: Math.max(laneSurface.stepsBack >= 0 ? -laneSurface.stepsBack : -1e6,
                Math.round(laneSurface.shownOffset) - halfTicks)
            readonly property int lastStep: Math.min(laneSurface.stepsForward >= 0 ? laneSurface.stepsForward : 1e6,
                Math.round(laneSurface.shownOffset) + halfTicks)

            Text {
                id: laneLabel
                x: 0
                y: Tokens.historyLabelTop
                text: laneSurface.label
                color: laneSurface.contentColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelMediumSize
                font.weight: laneSurface.armed ? Tokens.historyArmedLabelWeight : Tokens.historyLabelWeight
            }

            // how far this lane has moved, once it has: the ruler shows where, this says how many
            Text {
                visible: laneSurface.offset !== 0
                readonly property bool fitsCentred: ruler.centerX - implicitWidth / 2
                    > laneLabel.x + laneLabel.implicitWidth + Tokens.historyCountGap
                x: fitsCentred ? ruler.centerX - implicitWidth / 2
                    : ruler.width - implicitWidth
                y: Tokens.historyLabelTop
                text: laneSurface.countsSelected ? String(-laneSurface.offset)
                    : (laneSurface.offset > 0 ? "+" : "") + laneSurface.offset
                color: laneSurface.contentColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelMediumSize
                font.weight: Tokens.historyArmedLabelWeight
                font.features: { "tnum": 1 }
            }

            Repeater {
                model: Math.max(0, ruler.lastStep - ruler.firstStep + 1)
                Rectangle {
                    required property int index
                    readonly property int step: ruler.firstStep + index
                    readonly property bool isEnd: (laneSurface.stepsBack >= 0 && step === -laneSurface.stepsBack)
                        || (laneSurface.stepsForward >= 0 && step === laneSurface.stepsForward)
                    width: isEnd ? Tokens.historyEndTickWidth : Tokens.historyTickWidth
                    height: isEnd ? Tokens.historyEndTickHeight : Tokens.historyTickHeight
                    radius: width / 2
                    x: ruler.centerX + (step - laneSurface.shownOffset) * Tokens.historyTickSpacing - width / 2
                    y: ruler.tickBaseline - height
                    color: laneSurface.contentColor
                    opacity: Tokens.historyTickOpacity
                }
            }

            // where you are: fixed at the centre, the ticks slide under it
            Rectangle {
                width: Tokens.historyMarkWidth
                height: Tokens.historyMarkHeight
                radius: width / 2
                x: ruler.centerX - width / 2
                y: ruler.tickBaseline - height
                color: Tokens.historyMark
            }
        }
    }

    Column {
        id: column
        spacing: Tokens.segmentGap

        Column {
            id: lanes
            spacing: Tokens.segmentGap

            Lane {
                id: historyLane
                joinTop: true
                joinBottom: true
                minimumWidth: historyPanel.minimumWidth
                label: "Undo / Redo"
                armed: historyPanel.lane === historyPanel.laneHistory
            }
            Lane {
                id: selectLane
                joinTop: true
                joinBottom: historyPanel.showHint
                minimumWidth: historyPanel.minimumWidth
                label: "Select recent"
                countsSelected: true
                armed: historyPanel.lane === historyPanel.laneSelect
            }
        }

        // taught where it is being used, until the first step that lands (ugui's in-panel hint)
        ToolbarSegment {
            visible: historyPanel.showHint
            joinTop: true
            minimumWidth: historyPanel.minimumWidth
            barHeight: Tokens.historyHintHeight
            Text {
                text: "Drag sideways to step through history, up or down to switch lanes"
                color: Tokens.historyHintText
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelMediumSize
            }
        }
    }
}

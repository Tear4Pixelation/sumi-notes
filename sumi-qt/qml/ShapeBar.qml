import QtQuick
import Sumi

// The shape bar (docs/agent/shapes.md "Shape bar", qt-spike.md "Shape bar"): shown while a multi-point shape -
//  a polyline or a curve, anything the core places point by point (SumiHost::shapeProgress) - is being
//  placed, docked at the bottom.  Built as the floating action bar (docs/agent/ui-floating-bar.md) in Hiki's
//  connected surfaces: the shape's options as segments joined 2 apart, and Cancel (left) and Done (right) as
//  round toolbars of their own, detached from them.
//    Cancel | Start head, End head | Closed[, Rounded] [| Fit ----o----] | Done
//  Every option edits the shape being placed, live and with no undo step; the heads and rounding also arm the
//  next shape, as the options row's toggles do.  Done commits it as tapping its last point does (one undo
//  step); Cancel drops it (none).  The bar goes when the shape is finished, cancelled, or the tool changes:
//  the core finishes the shape then, and shapeProgress.active turns false.
//  Too narrow for one row (a phone), the curve's fit is stacked on top of the options, as wide as them.
Item {
    id: bar

    required property SumiCanvas canvas
    // the room it may take (the canvas less its margins); the fit stacks when one row would not fit
    property real availableWidth: 0

    readonly property var progress: canvas.shapeProgress
    readonly property bool active: progress.active === true
    readonly property bool curve: progress.hasTightness === true
    readonly property bool closed: progress.closed === true

    // widths from tokens, not from live widths (a pressed button's spring changes those)
    readonly property real roundWidth: Tokens.toolbarWidthFor(1)
    readonly property real headsWidth: Tokens.toolbarWidthFor(2)
    readonly property real shapeOptionsWidth: Tokens.toolbarWidthFor(progress.allowsRounding === true ? 2 : 1)
    readonly property real fitWidth: Tokens.toolbarWidthFor(0, fitLabel.implicitWidth + Tokens.toolbarSliderPaddingH
        + Tokens.buttonSpacing + Tokens.shapeBarFitSliderWidth)
    readonly property real optionsWidth: headsWidth + Tokens.segmentGap + shapeOptionsWidth
    readonly property real oneRowWidth: 2 * (roundWidth + Tokens.shapeBarDetachedGap) + optionsWidth
        + (curve ? Tokens.segmentGap + fitWidth : 0)
    readonly property bool fitStacked: curve && oneRowWidth > availableWidth

    visible: active
    width: mainRow.width
    height: mainRow.height + (fitStacked ? Tokens.toolbarHeight + Tokens.segmentGap : 0)

    // the curve's fit: in the row, or stacked over the options (joinBottom) on a phone
    ToolbarSegment {
        id: fitSegment
        visible: bar.curve
        joinLeft: !bar.fitStacked
        joinBottom: bar.fitStacked
        minimumWidth: bar.fitStacked ? bar.optionsWidth : 0
        // over the options, or in the row where fitSpacer keeps its place
        x: mainRow.x + optionsRow.x + (bar.fitStacked ? options.x : fitSpacer.x)
        y: bar.fitStacked ? 0 : mainRow.y
        Text {
            id: fitLabel
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: Tokens.toolbarSliderPaddingH
            // tightness: 0 the roundest curve, 1 through every point
            text: qsTr("Fit")
            color: Tokens.iconOnToolbar
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
        Item {
            width: (bar.fitStacked ? bar.optionsWidth - 2 * Tokens.toolbarPaddingH - fitLabel.implicitWidth
                - Tokens.buttonSpacing : Tokens.shapeBarFitSliderWidth + Tokens.toolbarSliderPaddingH)
            height: Tokens.buttonSize
            ToolbarSlider {
                id: fitSlider
                anchors.verticalCenter: parent.verticalCenter
                x: Tokens.toolbarSliderPaddingH
                width: parent.width - 2 * Tokens.toolbarSliderPaddingH
                stepSize: 0.01
                // follows the shape unless the user is dragging it (the core rounds to hundredths too)
                Binding on value {
                    when: !fitSlider.pressed
                    value: bar.progress.tightness !== undefined ? bar.progress.tightness : 0
                    restoreMode: Binding.RestoreNone
                }
                onMoved: bar.canvas.setShapeTightness(value)
                TooltipHover {
                    target: fitSlider
                    text: qsTr("How closely the curve follows your points")
                    pressed: fitSlider.pressed
                }
            }
        }
    }

    Row {
        id: mainRow
        y: bar.fitStacked ? Tokens.toolbarHeight + Tokens.segmentGap : 0
        spacing: Tokens.shapeBarDetachedGap

        // Cancel: first, round, on its own
        ToolbarSegment {
            BarButton {
                icon: "ic_menu_cancel"
                tooltip: qsTr("Cancel: discard this shape")
                onClicked: bar.canvas.cancelShape()
            }
        }

        Row {
            id: optionsRow
            spacing: Tokens.segmentGap

            Row {
                id: options
                spacing: Tokens.segmentGap

                ToolbarSegment {
                    joinRight: true
                    joinTop: bar.fitStacked
                    BarButton {
                        icon: "ic_menu_shape_head_start"
                        tooltip: bar.canvas.translate("Arrowhead at the start")
                        // a closed shape has no ends: its heads are kept but not drawn
                        enabled: bar.progress.allowsHeads === true && !bar.closed
                        selected: bar.progress.headStart === true && enabled
                        onClicked: bar.canvas.setShapeHead(true, !(bar.progress.headStart === true))
                    }
                    BarButton {
                        icon: "ic_menu_shape_head_end"
                        tooltip: bar.canvas.translate("Arrowhead at the end")
                        enabled: bar.progress.allowsHeads === true && !bar.closed
                        selected: bar.progress.headEnd === true && enabled
                        onClicked: bar.canvas.setShapeHead(false, !(bar.progress.headEnd === true))
                    }
                }

                ToolbarSegment {
                    joinLeft: true
                    joinRight: bar.curve && !bar.fitStacked
                    joinTop: bar.fitStacked
                    BarButton {
                        icon: "pentagon"
                        tooltip: qsTr("Close the shape")
                        // a closed shape needs three points (the core's tap on the first point asks the same)
                        enabled: bar.closed || (bar.progress.pointCount || 0) > 2
                        selected: bar.closed
                        onClicked: bar.canvas.setShapeClosed(!bar.closed)
                    }
                    BarButton {
                        visible: bar.progress.allowsRounding === true
                        icon: "ic_menu_shape_rounded"
                        tooltip: bar.canvas.translate("Round off the corners")
                        selected: bar.progress.rounded === true
                        onClicked: bar.canvas.setShapeRounded(!(bar.progress.rounded === true))
                    }
                }
            }
            // fitSegment's place while it fits in the row (it is the bar's child, so it can also stack)
            Item {
                id: fitSpacer
                visible: bar.curve && !bar.fitStacked
                width: fitSegment.width
                height: Tokens.toolbarHeight
            }
        }

        // Done: last, round, on its own, filled - the shape goes in as it is
        ToolbarSegment {
            containerColor: Tokens.shapeBarDoneContainer
            BarButton {
                icon: "ic_menu_accept"
                selected: true
                tooltip: qsTr("Done: add this shape")
                onClicked: bar.canvas.finishShape()
            }
        }
    }
}

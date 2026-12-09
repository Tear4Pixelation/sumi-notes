import QtQuick
import Sumi

// The canvas scroller over one pane (ugui: ScribbleWidget::setScroller / setScrollPosition / showScroller):
//  a thin bar along the right edge showing where the view is in the content, and a round handle on it that
//  drags the view.  Any scroll lights it up; it then dims to its rest opacity, or with the autoHideScroller
//  pref goes away entirely.  Not shown while the content fits the pane.  Lay it over the pane, the same size.
Item {
    id: scroller

    required property SumiPane pane
    required property SumiCanvas canvas

    readonly property real position: pane.scrollPosition
    readonly property real extent: pane.scrollExtent
    readonly property bool scrollable: position >= 0
    property bool paneShown: true  // the second pane, unsplit, is not

    // the pref is read again whenever one is written
    property int prefRevision: 0
    readonly property bool autoHide: {
        prefRevision
        return canvas.ready && !!canvas.prefValue("autoHideScroller", "bool")
    }
    Connections {
        target: scroller.canvas
        function onPrefsChanged() { scroller.prefRevision++ }
    }

    // lit while scrolling and for a moment after; held while the handle is dragged
    property bool lit: false
    onPositionChanged: wake()
    function wake() {
        if (!scrollable)
            return
        lit = true
        idleTimer.restart()
    }
    Timer {
        id: idleTimer
        interval: Tokens.scrollerIdleDelay
        onTriggered: if (!handleMouse.pressed) scroller.lit = false
    }

    readonly property real indicatorLength: Math.max(Tokens.scrollerIndicatorMinLength, height * extent)
    readonly property real indicatorTravel: Math.max(0, height - indicatorLength)
    readonly property real indicatorY: indicatorTravel * Math.max(0, position)

    opacity: lit ? 1 : (autoHide ? 0 : Tokens.scrollerRestOpacity)
    Behavior on opacity { NumberAnimation { duration: Tokens.scrollerFadeDuration } }
    visible: paneShown && scrollable && opacity > 0

    Rectangle {
        id: indicator
        x: scroller.width - width - Tokens.scrollerIndicatorMargin
        y: scroller.indicatorY
        width: Tokens.scrollerIndicatorWidth
        height: scroller.indicatorLength
        radius: width / 2
        color: Tokens.scrollerIndicator
    }

    // the handle, centred on the indicator at the pane's right edge
    Rectangle {
        id: handle
        width: Tokens.scrollerHandleSize
        height: Tokens.scrollerHandleSize
        radius: width / 2
        x: scroller.width - width
        y: Math.max(0, Math.min(scroller.height - height, indicator.y + (indicator.height - height) / 2))
        color: Tokens.scrollerHandle
        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height / 2 - height + Tokens.scrollerHandleIconOverlap
            name: "chevron_up"
            color: Tokens.scrollerHandleIcon
            size: Tokens.scrollerHandleIconSize
        }
        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height / 2 - Tokens.scrollerHandleIconOverlap
            name: "chevron_down"
            color: Tokens.scrollerHandleIcon
            size: Tokens.scrollerHandleIconSize
        }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Tokens.scrollerHandleIcon
            opacity: handleMouse.pressed ? Tokens.pressedStateOpacity : handleMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }

        MouseArea {
            id: handleMouse
            anchors.fill: parent
            hoverEnabled: true
            preventStealing: true
            // where on the indicator the drag took hold, so it does not jump to the pointer
            property real grab: 0
            onPressed: mouse => {
                grab = mapToItem(scroller, mouse.x, mouse.y).y - indicator.y
                scroller.wake()
            }
            onPositionChanged: mouse => {
                if (!pressed || scroller.indicatorTravel <= 0)
                    return
                const along = mapToItem(scroller, mouse.x, mouse.y).y - grab
                scroller.pane.scrollTo(Math.max(0, Math.min(1, along / scroller.indicatorTravel)))
            }
            onReleased: idleTimer.restart()
        }
    }
}

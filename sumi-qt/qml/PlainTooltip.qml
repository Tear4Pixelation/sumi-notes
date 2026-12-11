import QtQuick
import QtQuick.Controls
import Sumi

// M3 plain tooltip (androidx Compose material3 PlainTooltip): one line or a few of bodySmall on the inverse
//  surface, 4 px corners, 8 x 4 padding, at most 200 wide, 4 from its anchor.  There is one, in Main.qml;
//  it shows what Tooltips (the singleton the buttons report hover to) holds.
// It lives in the window's overlay above every popup, so buttons inside menus and dialogs get one too, and
//  it takes no input: nothing under it stops working while it is up.
// Placement: centred on the anchor, below it in the window's top half (the top bar, the toolbars under it)
//  and above it in the bottom half (the navigation bar, the select bars), clamped into the window.
Item {
    id: tooltip

    parent: Overlay.overlay
    z: Tokens.tooltipZ
    width: box.width
    height: box.height

    readonly property Item target: Tooltips.target
    property bool due: false        // the delay has run out for this target
    property bool wasShowing: false // one was up a moment ago: the next button's shows at once
    readonly property bool shown: due && target !== null && Tooltips.text !== "" && target.visible
        && target.enabled   // a button disabled under the pointer (Undo at the start) stops hearing it
        && target.Window.window === tooltip.Window.window  // each window has its own (DocumentWindow.qml)

    opacity: shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }

    onTargetChanged: {
        if (target === null) {
            wasShowing = due
            due = false
            graceTimer.restart()
            delayTimer.stop()
            return
        }
        if (wasShowing || due) {
            due = true
            place()
        }
        else
            delayTimer.restart()
    }
    onShownChanged: if (shown) place()

    function place() {
        if (!target || !parent)
            return
        const anchor = target.mapToItem(parent, 0, 0)
        const windowWidth = parent.width
        const windowHeight = parent.height
        const below = anchor.y + target.height / 2 < windowHeight / 2
        const left = anchor.x + (target.width - width) / 2
        x = Math.max(Tokens.tooltipWindowMargin, Math.min(left, windowWidth - width - Tokens.tooltipWindowMargin))
        y = below ? anchor.y + target.height + Tokens.tooltipAnchorGap : anchor.y - height - Tokens.tooltipAnchorGap
    }

    Timer {
        id: delayTimer
        interval: Tokens.tooltipDelayMs
        onTriggered: {
            tooltip.due = true
            tooltip.place()
        }
    }
    // leaving one button for its neighbour passes through the gap between them: within this the next one's
    //  tooltip skips the delay
    Timer {
        id: graceTimer
        interval: Tokens.tooltipDelayMs
        onTriggered: tooltip.wasShowing = false
    }

    Rectangle {
        id: box
        width: Math.max(Tokens.tooltipMinWidth, Math.min(Tokens.tooltipMaxWidth, label.implicitWidth + 2 * Tokens.tooltipPaddingH))
        height: Math.max(Tokens.tooltipMinHeight, label.implicitHeight + 2 * Tokens.tooltipPaddingV)
        radius: Tokens.tooltipCorner
        color: Tokens.tooltipContainer

        Text {
            id: label
            text: Tooltips.text
            x: Tokens.tooltipPaddingH
            width: box.width - 2 * Tokens.tooltipPaddingH
            anchors.verticalCenter: parent.verticalCenter
            horizontalAlignment: lineCount > 1 ? Text.AlignLeft : Text.AlignHCenter
            wrapMode: Text.Wrap
            color: Tokens.textOnTooltip
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodySmallSize
            lineHeight: Tokens.bodySmallLineHeight
            lineHeightMode: Text.FixedHeight
        }
    }
}

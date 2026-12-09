import QtQuick
import Sumi

// Reports the pointer resting on a button to Tooltips (the one PlainTooltip).  A HoverHandler, not the
//  button's MouseArea: it tells a mouse from a finger, and touch has no hover, so a finger never shows a
//  tooltip (a long press already means something on some buttons).  A pen hovering over the button counts
//  as hover, as in ugui.  A press hides the tooltip until the pointer leaves the button and comes back.
HoverHandler {
    id: hover

    required property Item target
    property string text: ""
    property bool pressed: false
    property bool suppressed: false   // pressed during this hover

    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
    readonly property bool showing: hovered && !suppressed && text !== ""

    function report() {
        if (showing)
            Tooltips.enter(target, text)
        else
            Tooltips.leave(target)
    }
    onShowingChanged: report()
    onTextChanged: if (showing) report()
    onPressedChanged: if (pressed) suppressed = true
    onHoveredChanged: if (!hovered) suppressed = false
    Component.onDestruction: Tooltips.leave(target)
}

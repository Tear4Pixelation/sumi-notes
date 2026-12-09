pragma Singleton
import QtQuick

// The one plain tooltip's state (docs/agent/qt-spike.md "Tooltips"): BarButton and IconButton report the
//  mouse resting on them here, and the single PlainTooltip in Main.qml shows `text` beside `target` after
//  Tokens.tooltipDelayMs.  One shared tooltip, as ugui's Tooltips::inst: moving to the next button moves it.
// Hover only.  The buttons report through a HoverHandler that accepts the mouse and the touchpad, so a
//  finger never brings one up (a long press already means something on some buttons), and a press hides it
//  until the pointer leaves and comes back (M3: a tooltip is dismissed by acting on its anchor).
QtObject {
    property Item target: null
    property string text: ""

    // what a button shows: its tooltip, and its shortcut in parentheses when the action has one
    function label(title, shortcut) {
        if (title === "")
            return ""
        return shortcut !== "" ? title + " (" + shortcut + ")" : title
    }

    // a thickness preset's tooltip, ugui's words (PenToolbar's width buttons): "%.2g line heights" for a
    //  relative pen, "%.1f" otherwise
    function penWidth(canvas, width, relative) {
        if (relative)
            return canvas.translate("Pen width: %.2g line heights").replace("%.2g", String(Number(Number(width).toPrecision(2))))
        return canvas.translate("Pen width: %.1f").replace("%.1f", Number(width).toFixed(1))
    }

    function enter(item, label) {
        if (label === "") {
            leave(item)
            return
        }
        target = item
        text = label
    }

    function leave(item) {
        if (target === item) {
            target = null
            text = ""
        }
    }
}

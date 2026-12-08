import QtQuick
import QtQuick.Templates as T
import Sumi

// A menu built from free content rather than item entries (Hiki's HikiMenu with `custom` and `field`
//  segments): the children are segments - MenuSegment groups and MenuFieldSegment stadiums - stacked
//  menuGroupGap apart as connected surfaces.  Positioned and dismissed like MenuPopup and TagMenu: below an
//  item (openBelow) or at a point (openAt), clamped into the window, modal without a dim so the closing
//  press is used up, Escape as a window shortcut.  The pen quick settings' menus (ColorMenu, PenWidthMenu,
//  PenOptionsMenu) are built on it.
T.Popup {
    id: panel

    default property alias segments: column.data

    property real anchorX: 0
    property real anchorY: 0
    property bool alignRight: false
    function openBelow(item, alignRightEdge, gap) {
        const corner = item.mapToItem(parent, alignRightEdge ? item.width : 0, item.height)
        anchorX = corner.x
        anchorY = corner.y + (gap === undefined ? Tokens.menuOffset : gap)
        alignRight = !!alignRightEdge
        open()
    }
    // under a toolbar (joined to it like a segment, gap toolbarMenuGap), its left edge at a button's
    function openUnder(toolbar, button) {
        anchorX = button.mapToItem(parent, 0, 0).x
        anchorY = toolbar.mapToItem(parent, 0, toolbar.height).y + Tokens.toolbarMenuGap
        alignRight = false
        open()
    }
    function openAt(item, pointX, pointY) {
        const point = item.mapToItem(parent, pointX, pointY)
        anchorX = point.x
        anchorY = point.y
        alignRight = false
        open()
    }

    parent: T.Overlay.overlay
    padding: 0
    margins: Tokens.menuOffset
    modal: true
    dim: false
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    background: null
    // a template Popup has no implicit size of its own; clamped with it (see TagMenu)
    implicitWidth: column.implicitWidth
    implicitHeight: column.implicitHeight
    x: Math.max(Tokens.menuOffset, Math.min(alignRight ? anchorX - implicitWidth : anchorX,
        (parent ? parent.width : 0) - implicitWidth - Tokens.menuOffset))
    y: Math.max(Tokens.menuOffset, Math.min(anchorY, (parent ? parent.height : 0) - implicitHeight - Tokens.menuOffset))

    Shortcut {
        sequence: "Escape"
        enabled: panel.visible
        onActivated: panel.close()
    }

    contentItem: Column {
        id: column
        spacing: Tokens.menuGroupGap
    }
}

import QtQuick
import QtQuick.Templates as T
import Sumi

// An M3 modal navigation drawer (docs/agent/qt-spike.md, "Phone layout"): on a phone the library's rail and
//  the editor's sidebar slide in over a scrim instead of standing docked beside the content.  It closes on a
//  tap on the scrim, a swipe back towards its edge, Escape, or whatever its content does when something is
//  picked (the caller closes it).  It never opens by an edge swipe: on the editor that swipe is a stroke.
// The content is a single item filling the drawer; the drawer's own padding keeps it clear of the safe area.
T.Drawer {
    id: drawer

    // the window's safe area on the drawer's sides (the status bar, a landscape notch)
    property real insetTop: 0
    property real insetBottom: 0
    property real insetSide: 0

    parent: T.Overlay.overlay
    edge: Qt.LeftEdge
    width: Math.min(Tokens.drawerWidth + insetSide, (parent ? parent.width : 0) - Tokens.drawerMaxWidthInset)
    height: parent ? parent.height : 0
    modal: true
    dim: true
    // no edge swipe to open (on the editor it would take a stroke from the page); a swipe still closes it
    dragMargin: 0
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    topPadding: insetTop
    bottomPadding: insetBottom
    leftPadding: edge === Qt.LeftEdge ? insetSide : 0
    rightPadding: edge === Qt.RightEdge ? insetSide : 0

    T.Overlay.modal: Rectangle {
        color: Tokens.scrim
        Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
    }

    background: Rectangle {
        color: Tokens.drawerContainer
        readonly property real openSideCorner: Tokens.drawerCorner
        topRightRadius: drawer.edge === Qt.LeftEdge ? openSideCorner : 0
        bottomRightRadius: drawer.edge === Qt.LeftEdge ? openSideCorner : 0
        topLeftRadius: drawer.edge === Qt.RightEdge ? openSideCorner : 0
        bottomLeftRadius: drawer.edge === Qt.RightEdge ? openSideCorner : 0
    }

    enter: Transition {
        NumberAnimation { property: "position"; to: 1; duration: Tokens.drawerOpenMs; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "position"; to: 0; duration: Tokens.drawerCloseMs; easing.type: Easing.InCubic }
    }

    Shortcut {
        sequence: "Escape"
        enabled: drawer.visible
        onActivated: drawer.close()
    }
}

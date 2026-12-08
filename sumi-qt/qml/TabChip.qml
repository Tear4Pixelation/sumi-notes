import QtQuick
import Sumi

// An open document in the top bar: one of the joined tab surfaces (as the toolbars are joined: full
//  outer corners, innerCorner where it meets a neighbour).  The active one is a full pill, takes the toolbar's color and
//  carries the close button, as in the ugui bar (docs/agent/top-tab-bar.md: close on the active tab only).
//  Titles elide; the bar shares its width equally among the tabs.
Item {
    id: tab

    property string title: ""
    property bool active: false
    property bool joinLeft: false
    property bool joinRight: false
    signal clicked()
    signal closeClicked()
    // right click (the active tab's menu: Rename, Manage Tags)
    signal menuRequested()
    // dragged past the drag distance: positions in the scene (the split view takes a tab dropped on the
    //  canvas, SplitPanes.qml); a drag is no click
    signal dragMoved(point scenePos)
    signal dragReleased(point scenePos)

    // reordering along the bar (TopBar.qml): the chip is moved by `shift` from its place in the row.  The
    //  chips the dragged one passes slide a slot aside (animated); the dragged one follows the pointer
    //  (not animated) and is drawn above the others
    property real shift: 0
    property bool dragged: false
    property bool shiftAnimated: false
    // where the press landed, in the scene: the origin of a drag's distance
    property point pressScenePos
    transform: Translate { x: tab.shift }
    z: dragged ? 1 : 0
    Behavior on shift {
        enabled: tab.shiftAnimated && !tab.dragged
        SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping }
    }

    implicitHeight: Tokens.tabHeight
    implicitWidth: Tokens.tabPaddingH * 2 + label.implicitWidth
        + (active ? Tokens.topBarSpacing + Tokens.tabCloseSize : 0)

    readonly property color contentColor: active ? Tokens.textOnActiveTab : Tokens.tabText

    // the active tab is a full pill even between neighbours (user decision), the others are joined
    property real leftRadius: active ? height / 2 : joinLeft ? Tokens.innerCorner : Tokens.tabCorner
    property real rightRadius: active ? height / 2 : joinRight ? Tokens.innerCorner : Tokens.tabCorner
    Behavior on leftRadius { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
    Behavior on rightRadius { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }

    Rectangle {
        anchors.fill: parent
        topLeftRadius: tab.leftRadius
        bottomLeftRadius: tab.leftRadius
        topRightRadius: tab.rightRadius
        bottomRightRadius: tab.rightRadius
        color: tab.active ? Tokens.activeTabContainer : Tokens.tabContainer
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
    }

    Rectangle {
        anchors.fill: parent
        topLeftRadius: tab.leftRadius
        bottomLeftRadius: tab.leftRadius
        topRightRadius: tab.rightRadius
        bottomRightRadius: tab.rightRadius
        color: tab.contentColor
        opacity: mouse.pressed ? Tokens.pressedStateOpacity : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
        Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        property point pressPos
        property bool dragging: false
        onPressed: event => {
            pressPos = Qt.point(event.x, event.y)
            tab.pressScenePos = mapToItem(null, event.x, event.y)
            dragging = false
        }
        onPositionChanged: event => {
            if (!(pressedButtons & Qt.LeftButton))
                return
            if (!dragging && Math.hypot(event.x - pressPos.x, event.y - pressPos.y) >= Qt.styleHints.startDragDistance)
                dragging = true
            if (dragging)
                tab.dragMoved(mapToItem(null, event.x, event.y))
        }
        onReleased: event => {
            if (dragging && event.button === Qt.LeftButton)
                tab.dragReleased(mapToItem(null, event.x, event.y))
        }
        onClicked: event => {
            if (event.button === Qt.RightButton)
                tab.menuRequested()
            else if (!dragging)
                tab.clicked()
        }
    }

    Text {
        id: label
        anchors.left: parent.left
        anchors.leftMargin: Tokens.tabPaddingH
        anchors.right: tab.active ? close.left : parent.right
        anchors.rightMargin: tab.active ? Tokens.topBarSpacing : Tokens.tabPaddingH
        anchors.verticalCenter: parent.verticalCenter
        text: tab.title
        elide: Text.ElideRight
        color: tab.contentColor
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.labelLargeSize
        font.weight: Tokens.labelLargeWeight
    }

    // close: a small icon button inside the pill
    Item {
        id: close
        visible: tab.active
        width: Tokens.tabCloseSize
        height: Tokens.tabCloseSize
        anchors.right: parent.right
        anchors.rightMargin: (Tokens.tabHeight - Tokens.tabCloseSize) / 2
        anchors.verticalCenter: parent.verticalCenter

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: tab.contentColor
            opacity: closeMouse.pressed ? Tokens.pressedStateOpacity : closeMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Icon {
            anchors.centerIn: parent
            name: "ic_menu_cancel"
            color: tab.contentColor
            size: Tokens.tabCloseIconSize
        }
        MouseArea {
            id: closeMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: tab.closeClicked()
        }
    }
}

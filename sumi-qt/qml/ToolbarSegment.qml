import QtQuick
import QtQuick.Effects
import Sumi

// One M3 Expressive floating toolbar (Hiki's Toolbar): a row of BarButtons on its own elevated container
//  with full outer corners.  Several form connected (segmented) surfaces, joined like segmented buttons:
//  an edge that meets another toolbar (joinLeft/Right side by side, joinTop/Bottom when stacked) gets
//  innerCorner corners, innerCornerHovered while this toolbar is hovered.  The toolbars themselves sit segmentGap apart (FloatingToolbar).
Item {
    id: segment

    property bool joinLeft: false
    property bool joinRight: false
    property bool joinTop: false
    property bool joinBottom: false
    // a stacked toolbar is as wide as the one it sits on
    property real minimumWidth: 0
    // room the toolbar is made wider by on either side of its content, which stays where it was: the bar
    //  grown to the width of the stacked toolbar below it (FloatingToolbar)
    property real extraLeft: 0
    property real extraRight: 0
    // the width the content alone asks for
    readonly property real naturalWidth: row.implicitWidth + 2 * Tokens.toolbarPaddingH
    property color containerColor: Tokens.toolbarContainer
    // a toolbar shorter or taller than the standard bar (the History panel's hint)
    property real barHeight: Tokens.toolbarHeight
    default property alias content: row.data

    implicitWidth: Math.max(minimumWidth, naturalWidth) + extraLeft + extraRight
    implicitHeight: barHeight
    width: implicitWidth
    height: implicitHeight

    property real inner: hover.hovered ? Tokens.innerCornerHovered : Tokens.innerCorner
    Behavior on inner { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
    readonly property real outer: height / 2

    Rectangle {
        anchors.fill: parent
        color: segment.containerColor
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
        topLeftRadius: segment.joinLeft || segment.joinTop ? segment.inner : segment.outer
        topRightRadius: segment.joinRight || segment.joinTop ? segment.inner : segment.outer
        bottomLeftRadius: segment.joinLeft || segment.joinBottom ? segment.inner : segment.outer
        bottomRightRadius: segment.joinRight || segment.joinBottom ? segment.inner : segment.outer
        layer.enabled: true
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Tokens.shadow
            shadowHorizontalOffset: 0
            shadowVerticalOffset: Tokens.shadowOffsetY
            shadowBlur: 1.0
            blurMax: Tokens.shadowBlur
        }
    }

    HoverHandler { id: hover }

    // takes every press on the toolbar, so a pen or mouse between the buttons never reaches the canvas
    //  under it (SumiCanvas::topmostInputItem)
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    Row {
        id: row
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: (segment.extraLeft - segment.extraRight) / 2
        spacing: Tokens.buttonSpacing
    }
}

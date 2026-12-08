import QtQuick
import Sumi

// One row of the sidebar's lists: Hiki's tree row (hiki/docs/ui-sidebar.md "Tree row"), a split button.
//  The leading segment holds the label (and a subtle trailing text, the page number) and is the row's
//  click; the trailing segment holds the row's buttons - extras revealed while the row is hovered or
//  selected, and the
//  chevron of an entry with children.  Without any of those the leading segment is one full pill.  Nesting
//  is the whole row's start margin, so the selection pill shifts and narrows with depth.
// extras: [{icon, onClicked, shown}] - `shown` keeps a button visible without hovering (a locked layer's lock).
Item {
    id: row

    property string label: ""
    property string subtleText: ""
    property string icon: ""
    property int level: 0
    property bool selected: false
    property bool dimmed: false        // a hidden layer
    property bool hasChildren: false
    property bool expanded: true
    property var extras: []
    signal clicked()
    signal chevronClicked()
    // right click, at a point in the row's coordinates
    signal menuRequested(real x, real y)

    implicitHeight: Tokens.rowHeight + Tokens.rowGap

    // hovered, or the selected row (Hiki's touch rule; a pen or finger has no hover, and Sumi is a tablet app)
    readonly property bool revealed: hover.hovered || selected
    readonly property var shownExtras: extras.filter(extra => revealed || extra.shown)
    readonly property bool split: hasChildren || shownExtras.length > 0
    readonly property color contentColor: selected ? Tokens.textOnRowSelected : Tokens.rowText
    readonly property real full: Tokens.rowHeight / 2

    // the corners facing the other segment: 4 at rest, 8 hovered, 12 pressed (split-button spec)
    property real innerCorner: leadingMouse.pressed || trailingPressed ? Tokens.rowInnerCornerPressed
        : hover.hovered ? Tokens.rowInnerCornerHovered : Tokens.rowInnerCorner
    property bool trailingPressed: false
    Behavior on innerCorner { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }

    HoverHandler { id: hover }

    Item {
        id: body
        x: row.level * Tokens.rowIndent
        y: Tokens.rowGap / 2
        width: row.width - x
        height: Tokens.rowHeight

        // --- leading segment ---
        Item {
            id: leading
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.right: row.split ? trailing.left : parent.right
            anchors.rightMargin: row.split ? Tokens.segmentGap : 0
            opacity: row.dimmed ? Tokens.disabledContentOpacity : 1

            readonly property real rightRadius: row.split ? row.innerCorner : row.full

            Rectangle {
                anchors.fill: parent
                topLeftRadius: row.full
                bottomLeftRadius: row.full
                topRightRadius: leading.rightRadius
                bottomRightRadius: leading.rightRadius
                color: row.selected ? Tokens.rowSelected : "transparent"
                Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
            }
            // state layer
            Rectangle {
                anchors.fill: parent
                topLeftRadius: row.full
                bottomLeftRadius: row.full
                topRightRadius: leading.rightRadius
                bottomRightRadius: leading.rightRadius
                color: row.contentColor
                opacity: leadingMouse.pressed ? Tokens.pressedStateOpacity
                    : leadingMouse.containsMouse ? Tokens.hoverStateOpacity : 0
                Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
            }

            Icon {
                id: leadingIcon
                visible: row.icon !== ""
                anchors.left: parent.left
                anchors.leftMargin: Tokens.rowPaddingH
                anchors.verticalCenter: parent.verticalCenter
                name: row.icon
                size: Tokens.rowIconSize
                color: row.selected ? Tokens.textOnRowSelected : Tokens.rowSubtle
            }

            Text {
                id: labelText
                anchors.left: leadingIcon.visible ? leadingIcon.right : parent.left
                anchors.leftMargin: leadingIcon.visible ? Tokens.rowIconGap : Tokens.rowPaddingH
                anchors.right: subtle.left
                anchors.rightMargin: subtle.text ? Tokens.rowIconGap : 0
                anchors.verticalCenter: parent.verticalCenter
                text: row.label
                elide: Text.ElideRight
                color: row.contentColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }

            Text {
                id: subtle
                anchors.right: parent.right
                anchors.rightMargin: Tokens.rowPaddingH
                anchors.verticalCenter: parent.verticalCenter
                text: row.subtleText
                color: row.selected ? Tokens.textOnRowSelected : Tokens.rowSubtle
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
            }

            MouseArea {
                id: leadingMouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: mouse => {
                    if (mouse.button === Qt.RightButton) {
                        const point = mapToItem(row, mouse.x, mouse.y)
                        row.menuRequested(point.x, point.y)
                    }
                    else
                        row.clicked()
                }
                onPressAndHold: mouse => {
                    const point = mapToItem(row, mouse.x, mouse.y)
                    row.menuRequested(point.x, point.y)
                }
            }
        }

        // --- trailing segment: the extras, then the chevron ---
        Item {
            id: trailing
            visible: row.split
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            // an expanded entry with nothing else showing: a full circle around the chevron (Hiki)
            readonly property bool round: row.hasChildren && row.expanded && row.shownExtras.length === 0
            width: Math.max(round ? Tokens.rowHeight : 0, buttons.implicitWidth + 2 * Tokens.trailingSegmentPadding)

            readonly property real leftRadius: round ? row.full : row.innerCorner

            Rectangle {
                anchors.fill: parent
                topLeftRadius: trailing.leftRadius
                bottomLeftRadius: trailing.leftRadius
                topRightRadius: row.full
                bottomRightRadius: row.full
                color: row.selected ? Tokens.rowSelected : "transparent"
            }

            Row {
                id: buttons
                anchors.centerIn: parent
                Repeater {
                    model: row.shownExtras
                    TrailingButton {
                        required property var modelData
                        icon: modelData.icon
                        onClicked: modelData.onClicked()
                    }
                }
                TrailingButton {
                    visible: row.hasChildren
                    icon: row.expanded ? "chevron_up" : "chevron_down"
                    // optical centring in the collapsed split shape (split-button spec)
                    transform: Translate { x: row.expanded ? 0 : -1 }
                    onClicked: row.chevronClicked()
                }
            }
        }
    }

    // a 32 button with a round 28 state layer
    component TrailingButton: Item {
        id: button
        property string icon: ""
        signal clicked()
        width: Tokens.trailingButtonSize
        height: Tokens.trailingButtonSize

        Rectangle {
            anchors.centerIn: parent
            width: Tokens.trailingStateLayerSize
            height: width
            radius: width / 2
            color: row.contentColor
            opacity: mouse.pressed ? Tokens.pressedStateOpacity : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
            Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
        }
        Icon {
            anchors.centerIn: parent
            name: button.icon
            size: Tokens.rowIconSize
            color: row.selected ? Tokens.textOnRowSelected : Tokens.rowSubtle
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onPressedChanged: row.trailingPressed = pressed
            onClicked: button.clicked()
        }
    }
}

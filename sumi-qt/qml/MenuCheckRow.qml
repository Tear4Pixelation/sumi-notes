import QtQuick
import Sumi

// A row of a search menu (TagMenu): a menu item (MenuItemDelegate's sizes, corners and state layer) with
//  either Hiki's checkbox in the leading slot (checkable: HikiMenu's checkboxItem, an M3 checkbox, 18 box,
//  checked in the selected colors, no selected fill; the menu stays open) or an icon.  `indent` moves the
//  leading slot right (a tag's tree level).  `highlighted` is the keyboard's row (the search field's Up and
//  Down), drawn as the focus state layer.
Item {
    id: row

    property string text: ""
    property string tooltip: ""   // on hover (Tooltips.qml): what the item does, where its label does not say
    property string icon: ""
    property bool checkable: false
    property bool checked: false
    property bool highlighted: false
    property real indent: 0
    property bool menuTop: false
    property bool menuBottom: false
    property bool danger: false        // a destructive item, in the error colour (MenuItemDelegate's danger)
    property string trailingText: ""   // after the label, at the end (a value, a shortcut)
    // the one picked of a choice (a tool's submode in the phone's quick settings): MenuItemDelegate's selected
    //  item, filled in the selected colors
    property bool selected: false
    signal clicked()

    readonly property color disabledColor: Tokens.vibrant ? Tokens.menuText : Tokens.disabledContent
    readonly property color contentColor: selected ? Tokens.iconOnSelected
        : !enabled ? disabledColor : danger ? Tokens.menuDanger : Tokens.menuText
    readonly property color iconColor: selected ? Tokens.iconOnSelected
        : !enabled ? disabledColor : danger ? Tokens.menuDanger : Tokens.menuIcon

    implicitHeight: Tokens.menuItemHeight
    implicitWidth: Tokens.menuItemPaddingH * 2 + indent + Tokens.menuIconSize + Tokens.menuIconLabelGap
        + label.implicitWidth + (trailingText !== "" ? Tokens.menuTrailingGap + trailing.implicitWidth : 0)

    readonly property bool lit: mouse.containsMouse || mouse.pressed || highlighted || selected
    readonly property real topCorner: lit ? Tokens.menuItemActiveCorner : menuTop ? Tokens.menuItemEndCorner : Tokens.menuItemInnerCorner
    readonly property real bottomCorner: lit ? Tokens.menuItemActiveCorner : menuBottom ? Tokens.menuItemEndCorner : Tokens.menuItemInnerCorner

    Rectangle {
        visible: row.selected
        anchors.fill: parent
        radius: Tokens.menuItemActiveCorner
        color: Tokens.selectedContainer
        opacity: row.enabled ? 1 : Tokens.disabledContentOpacity
    }
    // state layer
    Rectangle {
        anchors.fill: parent
        topLeftRadius: row.topCorner
        topRightRadius: row.topCorner
        bottomLeftRadius: row.bottomCorner
        bottomRightRadius: row.bottomCorner
        color: row.contentColor
        opacity: !row.enabled ? 0 : mouse.pressed ? Tokens.pressedStateOpacity
            : row.highlighted ? Tokens.focusStateOpacity : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
        Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
    }

    Row {
        anchors.left: parent.left
        anchors.leftMargin: Tokens.menuItemPaddingH + row.indent
        anchors.right: trailing.visible ? trailing.left : parent.right
        anchors.rightMargin: trailing.visible ? Tokens.menuTrailingGap : Tokens.menuItemPaddingH
        anchors.verticalCenter: parent.verticalCenter
        spacing: Tokens.menuIconLabelGap
        opacity: row.enabled ? 1 : Tokens.disabledContentOpacity

        Item {
            width: Tokens.menuIconSize
            height: Tokens.menuIconSize
            visible: row.checkable || row.icon !== ""
            Rectangle {
                visible: row.checkable
                anchors.centerIn: parent
                width: Tokens.menuCheckboxSize
                height: Tokens.menuCheckboxSize
                radius: Tokens.menuCheckboxCorner
                color: row.checked ? (row.enabled ? Tokens.menuCheckboxChecked : row.disabledColor) : "transparent"
                border.width: row.checked ? 0 : Tokens.menuCheckboxBorder
                border.color: row.enabled ? Tokens.menuCheckboxOutline : row.disabledColor
                Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
                Icon {
                    anchors.centerIn: parent
                    visible: row.checked
                    name: "check"
                    color: row.enabled ? Tokens.iconOnMenuCheckbox : Tokens.toolbarContainer
                    size: Tokens.menuCheckboxGlyphSize
                }
            }
            Icon {
                visible: !row.checkable
                anchors.centerIn: parent
                name: row.icon
                color: row.iconColor
                size: Tokens.menuIconSize
            }
        }

        Text {
            id: label
            width: parent.width - (parent.children[0].visible ? Tokens.menuIconSize + Tokens.menuIconLabelGap : 0)
            text: row.text
            elide: Text.ElideRight
            color: row.contentColor
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
    }

    Text {
        id: trailing
        visible: row.trailingText !== ""
        anchors.right: parent.right
        anchors.rightMargin: Tokens.menuItemPaddingH
        anchors.verticalCenter: parent.verticalCenter
        text: row.trailingText
        color: row.iconColor
        opacity: row.enabled ? 1 : Tokens.disabledContentOpacity
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.labelLargeSize
    }

    TooltipHover {
        target: row
        text: row.tooltip
        pressed: mouse.pressed
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: row.enabled
        onClicked: row.clicked()
    }
}

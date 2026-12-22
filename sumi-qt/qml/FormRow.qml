import QtQuick
import Sumi

// One row of a connected list on a dialog (Page Setup, Change Margin, Theme): Settings' rows on a dialog, 2
//  apart, the list's ends rounded 16 and the joins 4 (`first`, `last`).  The label at the start, the control
//  (the default children, each vertically centred by its own anchors) at the end.  `clickable` makes the
//  whole row a button with a state layer (a switch row, a menu field).
Item {
    id: row

    property string label: ""
    property bool first: false
    property bool last: false
    property bool clickable: false
    default property alias control: controlHolder.data
    signal clicked()

    width: parent ? parent.width : Tokens.formColumnWidth
    height: Tokens.formRowHeight

    readonly property real topCorner: first ? Tokens.settingsListOuterCorner : Tokens.settingsListInnerCorner
    readonly property real bottomCorner: last ? Tokens.settingsListOuterCorner : Tokens.settingsListInnerCorner

    Rectangle {
        anchors.fill: parent
        color: Tokens.formRow
        topLeftRadius: row.topCorner
        topRightRadius: row.topCorner
        bottomLeftRadius: row.bottomCorner
        bottomRightRadius: row.bottomCorner
    }
    Rectangle {
        visible: row.clickable
        anchors.fill: parent
        color: Tokens.textOnFormRow
        topLeftRadius: row.topCorner
        topRightRadius: row.topCorner
        bottomLeftRadius: row.bottomCorner
        bottomRightRadius: row.bottomCorner
        opacity: rowMouse.pressed ? Tokens.pressedStateOpacity : rowMouse.containsMouse ? Tokens.hoverStateOpacity : 0
    }
    // under the control, so the control's own buttons get their presses
    MouseArea {
        id: rowMouse
        anchors.fill: parent
        enabled: row.clickable && row.enabled
        hoverEnabled: true
        onClicked: row.clicked()
    }
    Text {
        anchors.left: parent.left
        anchors.leftMargin: Tokens.formRowPaddingH
        anchors.right: controlHolder.left
        anchors.rightMargin: Tokens.buttonSpacing
        anchors.verticalCenter: parent.verticalCenter
        text: row.label
        elide: Text.ElideRight
        color: Tokens.textOnFormRow
        opacity: row.enabled ? 1 : Tokens.disabledContentOpacity
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.bodyMediumSize
    }
    Item {
        id: controlHolder
        opacity: row.enabled ? 1 : Tokens.disabledContentOpacity
        anchors.right: parent.right
        anchors.rightMargin: Tokens.formRowPaddingH / 2
        width: childrenRect.width
        height: parent.height
    }
}

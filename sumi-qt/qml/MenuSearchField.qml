import QtQuick
import QtQuick.Templates as T
import Sumi

// A menu's search field: Hiki's LinkSearchField (editor/FormattingBar.kt), the field at the top of its search
//  menus (the /embed menu): an M3 outlined text field, 56 high, corners as the menu's end items (12), the
//  outline the menu icon color at 50 % (the text color, 2 wide, while focused), a leading search icon,
//  placeholder at 70 %.  Up and Down move the menu's highlight, Enter confirms; Escape is the menu's.
T.TextField {
    id: field

    signal moveHighlight(int step)
    signal confirmed()

    implicitHeight: Tokens.menuSearchFieldHeight
    leftPadding: Tokens.menuSearchFieldTextInset
    rightPadding: Tokens.menuSearchFieldIconInset
    verticalAlignment: TextInput.AlignVCenter
    color: Tokens.menuText
    selectionColor: Tokens.selectedContainer
    selectedTextColor: Tokens.iconOnSelected
    placeholderTextColor: Tokens.menuSearchPlaceholder
    font.family: Tokens.fontFamily
    font.pixelSize: Tokens.bodyLargeSize

    background: Rectangle {
        radius: Tokens.menuSearchFieldCorner
        color: "transparent"
        border.width: field.activeFocus ? Tokens.menuSearchFieldFocusedBorder : Tokens.menuSearchFieldBorder
        border.color: field.activeFocus ? Tokens.menuSearchOutlineFocused : Tokens.menuSearchOutline
    }

    Icon {
        x: Tokens.menuSearchFieldIconInset
        anchors.verticalCenter: parent.verticalCenter
        name: "ic_menu_search2"
        color: Tokens.menuIcon
        size: Tokens.menuSearchFieldIconSize
    }

    // the placeholder is drawn here: T.TextField leaves it to the style
    Text {
        x: field.leftPadding
        anchors.verticalCenter: parent.verticalCenter
        width: field.width - field.leftPadding - field.rightPadding
        visible: field.text === "" && field.preeditText === ""
        text: field.placeholderText
        color: field.placeholderTextColor
        font: field.font
        elide: Text.ElideRight
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Down) {
            field.moveHighlight(1)
            event.accepted = true
        } else if (event.key === Qt.Key_Up) {
            field.moveHighlight(-1)
            event.accepted = true
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            field.confirmed()
            event.accepted = true
        }
    }
}

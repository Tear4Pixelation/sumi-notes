import QtQuick
import QtQuick.Templates as T
import Sumi

// A menu's search field: Hiki's LinkSearchField with HikiMenuFieldDecoration (editor/FormattingBar.kt,
//  ui/menu/HikiMenu.kt): no container, border or indicator of its own - the menu puts it in a stadium segment
//  (MenuSurface, menuSearchContainer) - a leading search icon where the items' icons are, the text where
//  their labels start, the placeholder in the icon color.  Up and Down move the menu's highlight, Enter
//  confirms; Escape is the menu's.
T.TextField {
    id: field

    signal moveHighlight(int step)
    signal confirmed()

    implicitHeight: Tokens.menuSearchFieldHeight
    leftPadding: Tokens.menuSearchFieldTextInset
    rightPadding: Tokens.menuSearchFieldIconInset
    verticalAlignment: TextInput.AlignVCenter
    color: Tokens.menuSearchText
    selectionColor: Tokens.textSelection
    selectedTextColor: color
    cursorDelegate: TextCaret {}
    placeholderTextColor: Tokens.menuSearchIcon
    font.family: Tokens.fontFamily
    font.pixelSize: Tokens.bodyLargeSize


    Icon {
        x: Tokens.menuSearchFieldIconInset
        anchors.verticalCenter: parent.verticalCenter
        name: "ic_menu_search2"
        color: Tokens.searchFieldIcon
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

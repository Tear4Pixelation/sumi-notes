import QtQuick
import Sumi

// A connected button group's segment in a menu (SettingRow's ChoiceButton): selected a full pill in primary.
//  The pen's tip (PenOptionsMenu) and the tools' choice settings (ToolSettingsMenu).
Item {
    id: choice
    property string text: ""
    property bool selected: false
    property bool first: false
    property bool last: false
    signal clicked()
    implicitWidth: choiceLabel.implicitWidth + 2 * Tokens.choicePaddingH
    implicitHeight: Tokens.menuChoiceHeight
    readonly property real outer: height / 2
    readonly property real startCorner: selected || first ? outer : Tokens.menuChoiceInnerCorner
    readonly property real endCorner: selected || last ? outer : Tokens.menuChoiceInnerCorner
    readonly property color contentColor: selected ? Tokens.textOnMenuChoiceSelected : Tokens.textOnMenuChoice

    Rectangle {
        anchors.fill: parent
        topLeftRadius: choice.startCorner
        bottomLeftRadius: choice.startCorner
        topRightRadius: choice.endCorner
        bottomRightRadius: choice.endCorner
        color: choice.selected ? Tokens.menuChoiceSelected : Tokens.menuChoice
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
    }
    Rectangle {
        anchors.fill: parent
        topLeftRadius: choice.startCorner
        bottomLeftRadius: choice.startCorner
        topRightRadius: choice.endCorner
        bottomRightRadius: choice.endCorner
        color: choice.contentColor
        opacity: choiceMouse.pressed ? Tokens.pressedStateOpacity : choiceMouse.containsMouse ? Tokens.hoverStateOpacity : 0
    }
    Text {
        id: choiceLabel
        anchors.centerIn: parent
        text: choice.text
        color: choice.contentColor
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.labelLargeSize
        font.weight: Tokens.labelLargeWeight
    }
    MouseArea {
        id: choiceMouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: choice.clicked()
    }
}

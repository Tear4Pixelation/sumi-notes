import QtQuick
import QtQuick.Templates as T
import Sumi

// A number as a field segment's content (MenuFieldSegment): its label where the items' labels start, then
//  - , the value (typed, applied on Enter or when the field loses focus) and +.  The ugui spin box's parts:
//  the steps are the core's (onStep), the text is parsed by the core, so a value typed in percent or an
//  unedited one behaves as in the ugui box.
Item {
    id: stepper

    property string label: ""
    property string valueText: ""
    property string tooltip: ""   // on hover (Tooltips.qml): what the number does
    signal stepped(int steps)
    signal edited(string text)

    anchors.fill: parent
    // disabled (enabled: false, which also stops its buttons and field): its content at the disabled opacity
    opacity: enabled ? 1 : Tokens.disabledContentOpacity

    TooltipHover {
        target: stepper
        text: stepper.tooltip
    }

    Text {
        anchors.left: parent.left
        anchors.leftMargin: Tokens.menuSearchFieldIconInset
        anchors.right: minus.left
        anchors.verticalCenter: parent.verticalCenter
        elide: Text.ElideRight
        text: stepper.label
        color: Tokens.menuSearchText
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.labelLargeSize
        font.weight: Tokens.labelLargeWeight
    }

    StepButton {
        id: minus
        anchors.right: field.left
        anchors.verticalCenter: parent.verticalCenter
        icon: "ic_menu_minus"
        onClicked: stepper.stepped(-1)
    }

    T.TextField {
        id: field
        anchors.right: plus.left
        anchors.verticalCenter: parent.verticalCenter
        width: Tokens.stepperValueWidth
        height: Tokens.stepperButtonSize
        horizontalAlignment: TextInput.AlignHCenter
        verticalAlignment: TextInput.AlignVCenter
        color: Tokens.menuSearchText
        selectionColor: Tokens.textSelection
        selectedTextColor: color
        cursorDelegate: TextCaret {}
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.bodyLargeSize
        selectByMouse: true
        // the core's value while not being typed in
        Binding on text { value: stepper.valueText; when: !field.activeFocus }
        onAccepted: { stepper.edited(text); field.focus = false }
        onActiveFocusChanged: if (!activeFocus && text !== stepper.valueText) stepper.edited(text)
    }

    StepButton {
        id: plus
        anchors.right: parent.right
        anchors.rightMargin: Tokens.menuGroupPadding
        anchors.verticalCenter: parent.verticalCenter
        icon: "ic_menu_plus"
        onClicked: stepper.stepped(1)
    }

    component StepButton: Item {
        id: button
        property string icon: ""
        signal clicked()
        width: Tokens.stepperButtonSize
        height: Tokens.stepperButtonSize
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: Tokens.menuSearchText
            opacity: buttonMouse.pressed ? Tokens.pressedStateOpacity : buttonMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Icon {
            anchors.centerIn: parent
            name: button.icon
            color: button.enabled ? Tokens.menuSearchIcon : Tokens.disabledContent
            size: Tokens.menuIconSize
        }
        MouseArea {
            id: buttonMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: button.clicked()
        }
    }
}

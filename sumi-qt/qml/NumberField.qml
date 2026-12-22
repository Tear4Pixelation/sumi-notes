import QtQuick
import QtQuick.Templates as T
import Sumi

// The ugui text spin box as a row's control: - , the value (typed, applied on Enter or when the field loses
//  focus; anything that is not a number puts the value back) and +.  Steps and typed values are clamped to
//  from..to; `modified` hands the new value to the owner, which decides what it becomes (the margin snaps).
Row {
    id: field

    property real value: 0
    property real step: 1
    property real from: 0
    property real to: 100000
    property int decimals: 1
    signal modified(real value)

    anchors.verticalCenter: parent ? parent.verticalCenter : undefined

    function clamp(number) { return Math.min(to, Math.max(from, number)) }
    // as the core's %g: no trailing zeros
    function format(number) { return String(+number.toFixed(decimals)) }

    StepButton {
        icon: "ic_menu_minus"
        enabled: field.value > field.from
        onClicked: field.modified(field.clamp(field.value - field.step))
    }
    T.TextField {
        id: input
        anchors.verticalCenter: parent.verticalCenter
        width: Tokens.numberFieldWidth
        height: Tokens.numberButtonSize
        horizontalAlignment: TextInput.AlignHCenter
        verticalAlignment: TextInput.AlignVCenter
        color: Tokens.textOnFormRow
        selectionColor: Tokens.textSelection
        selectedTextColor: color
        cursorDelegate: TextCaret {}
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.bodyMediumSize
        selectByMouse: true
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        Binding on text { value: field.format(field.value); when: !input.activeFocus }
        function commit() {
            const number = parseFloat(text.replace(",", "."))
            if (isNaN(number))
                text = field.format(field.value)
            else if (number !== field.value)
                field.modified(field.clamp(number))
        }
        onAccepted: { commit(); focus = false }
        onActiveFocusChanged: if (!activeFocus) commit()
        background: Rectangle {
            radius: Tokens.fieldCorner
            color: "transparent"
            border.width: input.activeFocus ? 2 : 0
            border.color: Tokens.fieldOutlineFocused
        }
    }
    StepButton {
        icon: "ic_menu_plus"
        enabled: field.value < field.to
        onClicked: field.modified(field.clamp(field.value + field.step))
    }

    component StepButton: Item {
        id: button
        property string icon: ""
        signal clicked()
        anchors.verticalCenter: parent.verticalCenter
        width: Tokens.numberButtonSize
        height: Tokens.numberButtonSize
        opacity: enabled ? 1 : Tokens.disabledContentOpacity
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: Tokens.textOnFormRow
            opacity: buttonMouse.pressed ? Tokens.pressedStateOpacity : buttonMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Icon {
            anchors.centerIn: parent
            name: button.icon
            color: button.enabled ? Tokens.formSubtle : Tokens.disabledContent
            size: Tokens.menuIconSize
        }
        MouseArea {
            id: buttonMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: button.enabled
            onClicked: button.clicked()
        }
    }
}

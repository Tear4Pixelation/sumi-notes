import QtQuick
import Sumi

// A FormRow whose control is a switch, toggled by a tap anywhere on the row.  `toggled` asks the owner to
//  flip `checked`.
FormRow {
    id: switchRow
    property bool checked: false
    signal toggled()
    clickable: true
    onClicked: toggled()
    SettingSwitch {
        anchors.verticalCenter: parent.verticalCenter
        checked: switchRow.checked
        onToggled: switchRow.toggled()
    }
}

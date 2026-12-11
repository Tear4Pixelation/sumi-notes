import QtQuick
import Sumi

// The pen's less common options behind the quick settings' More button: what the ugui pen toolbar keeps in
//  its Pen Settings popup and its More Options menu (pentoolbar.cpp) - the Pen Tip (Flat / Round / Chisel,
//  a connected button group, and under a chisel Tilt the chisel where the stylus reports tilt), Pressure (percent, steps of 10 as the ugui box), the marker's and tape's line
//  offset for Center on Line (steps of 5), Snap to Grid and Draw Lines, and "Pen settings…", the rest of
//  Pen Settings (smoothing, simplification, shape snapping), which are preferences: the Settings dialog's
//  Pen & Touch page.
MenuPanel {
    id: menu

    required property SumiCanvas canvas
    signal settingsRequested(string pageId)

    readonly property var pen: canvas.pen

    function percentFrom(text, fallback) {
        const parsed = parseInt(text)
        return isNaN(parsed) ? fallback : parsed
    }

    MenuSegment {
        first: true
        label: qsTr("Pen tip")
        Row {
            x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
            width: parent.width - 2 * x
            spacing: Tokens.segmentGap
            bottomPadding: Tokens.menuGroupPadding
            Repeater {
                model: [qsTr("Flat"), qsTr("Round"), qsTr("Chisel")]
                ChoiceButton {
                    required property string modelData
                    required property int index
                    width: (parent.width - 2 * Tokens.segmentGap) / 3
                    text: modelData
                    selected: menu.pen.tip === index
                    first: index === 0
                    last: index === 2
                    onClicked: menu.canvas.setPenTip(index)
                }
            }
        }
        // Tilt the chisel: the nib turns with the stylus.  Only on a chisel, and only once a stylus that
        //  reports tilt has drawn here (the core remembers it: penReportsTilt) - without tilt it does nothing
        MenuCheckRow {
            visible: !!menu.pen.tiltOffered
            width: parent.width
            text: qsTr("Tilt the chisel")
            tooltip: qsTr("The nib turns with the pen's tilt instead of standing upright")
            checkable: true
            checked: !!menu.pen.tiltNib
            menuBottom: true
            onClicked: menu.canvas.setPenTiltNib(!menu.pen.tiltNib)
        }
    }

    MenuFieldSegment {
        StepperField {
            label: qsTr("Pressure")
            tooltip: menu.canvas.translate("How much thinner a light touch draws than a full press")
            valueText: (menu.pen.pressure || 0) + "%"
            onStepped: steps => menu.canvas.setPenPressure((menu.pen.pressure || 0) + 10 * steps)
            onEdited: text => menu.canvas.setPenPressure(menu.percentFrom(text, menu.pen.pressure))
        }
    }

    // Center on Line's offset: -100% glues the stroke to the line below, +100% to the top ruling
    MenuFieldSegment {
        visible: !!menu.pen.centerOffered
        StepperField {
            label: qsTr("Line offset")
            // ugui's offset popup has no tooltip; its comment's words (pentoolbar.cpp)
            tooltip: qsTr("Moves the centred stroke toward the bottom (-) or top (+) ruling of its line")
            valueText: (menu.pen.centerOffset || 0) + "%"
            onStepped: steps => menu.canvas.setPenCenterOffset((menu.pen.centerOffset || 0) + 5 * steps)
            onEdited: text => menu.canvas.setPenCenterOffset(menu.percentFrom(text, menu.pen.centerOffset))
        }
    }

    MenuSegment {
        last: true
        MenuCheckRow {
            width: parent.width
            text: qsTr("Snap to Grid")
            checkable: true
            checked: !!menu.pen.snapToGrid
            onClicked: menu.canvas.setPenSnapToGrid(!menu.pen.snapToGrid)
        }
        MenuCheckRow {
            width: parent.width
            text: qsTr("Draw Lines")
            checkable: true
            checked: !!menu.pen.drawLines
            onClicked: menu.canvas.setPenDrawLines(!menu.pen.drawLines)
        }
        MenuCheckRow {
            width: parent.width
            text: qsTr("Pen settings…")
            icon: "ic_menu_settings2"
            menuBottom: true
            onClicked: { menu.close(); menu.settingsRequested("input") }
        }
    }

    // a connected button group's segment (SettingRow's ChoiceButton): selected a full pill in primary
    component ChoiceButton: Item {
        id: choice
        property string text: ""
        property bool selected: false
        property bool first: false
        property bool last: false
        signal clicked()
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
}

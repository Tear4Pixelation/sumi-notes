import QtQuick
import Sumi

// The pen's less common options behind the quick settings' More button: what the ugui pen toolbar keeps in
//  its Pen Settings popup and its More Options menu (pentoolbar.cpp) - the Pen Tip (Flat / Round / Chisel,
//  a connected button group, and under a chisel Tilt the chisel where the stylus reports tilt), a chisel's
//  Custom angle (its fixed nib, greyed out while Tilt the chisel is on), Pressure (percent, steps of 10 as the ugui box), the marker's and tape's line
//  offset for Center on Line (steps of 5), Snap to Grid, and "Pen settings…", the rest of Pen Settings
//  (smoothing, curve fitting, shape snapping), which are preferences: the Settings dialog's Pen & Touch page.
// Per draw tool (pen.drawTool): the tape is a straight strip, so it has no tip, pressure, snap or Draw Lines -
//  only its line offset; Draw Lines is on the pen's and the marker's row itself (OptionsRow); the laser has
//  no More at all.
// With the highlighter in hand it starts with Highlighter opacity (the global preference, highlighter.md; it
//  was on the row itself, which made the row far too wide - user 2026-12-11).  Help is the last item but one:
//  the row's own Help button went into this menu for the same reason.
MenuPanel {
    id: menu

    required property SumiCanvas canvas
    // the highlighter is in hand (OptionsRow.highlighterActive)
    property bool highlighter: false
    signal settingsRequested(string pageId)
    signal helpRequested()

    readonly property var pen: canvas.pen
    readonly property bool tape: pen.drawTool === 3

    function percentFrom(text, fallback) {
        const parsed = parseInt(text)
        return isNaN(parsed) ? fallback : parsed
    }

    // the highlighter's opacity, the same preference as Settings
    MenuSegment {
        visible: menu.highlighter
        first: true
        label: qsTr("Highlighter opacity")
        HighlighterOpacityControl {
            width: parent.width
            canvas: menu.canvas
            labelColor: Tokens.menuText
            sliderWidth: width - Tokens.highlighterLabelWidth
        }
    }

    MenuSegment {
        visible: !menu.tape
        first: !menu.highlighter
        label: qsTr("Pen tip")
        Row {
            x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
            width: parent.width - 2 * x
            spacing: Tokens.segmentGap
            bottomPadding: Tokens.menuGroupPadding
            Repeater {
                model: [qsTr("Flat"), qsTr("Round"), qsTr("Chisel")]
                MenuChoiceButton {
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

    // Custom angle: the chisel's fixed nib, in degrees from the horizontal (90 upright, the default).  Every
    //  chisel has it, tilt hardware or not; while Tilt the chisel is on the stylus sets the nib, so it is
    //  greyed out (the core keeps it as the nib a sample without tilt falls back to)
    MenuFieldSegment {
        visible: !menu.tape && !!menu.pen.nibAngleOffered
        StepperField {
            label: qsTr("Custom angle")
            tooltip: qsTr("The chisel nib's angle from the horizontal: 90° stands it upright")
            enabled: !menu.pen.tiltNib
            valueText: Math.round(menu.pen.nibAngle === undefined ? 90 : menu.pen.nibAngle) + "°"
            onStepped: steps => menu.canvas.setPenNibAngle(Math.round(menu.pen.nibAngle) + 5 * steps)
            onEdited: text => {
                const degrees = parseFloat(text)
                if (!isNaN(degrees))
                    menu.canvas.setPenNibAngle(degrees)
            }
        }
    }

    MenuFieldSegment {
        visible: !menu.tape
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
            visible: !menu.tape
            width: parent.width
            text: qsTr("Snap to Grid")
            checkable: true
            checked: !!menu.pen.snapToGrid
            onClicked: menu.canvas.setPenSnapToGrid(!menu.pen.snapToGrid)
        }
        MenuCheckRow {
            width: parent.width
            text: menu.canvas.translate("Help")
            icon: "ic_menu_help"
            menuTop: menu.tape
            onClicked: { menu.close(); menu.helpRequested() }
        }
        MenuCheckRow {
            width: parent.width
            text: qsTr("Pen settings…")
            icon: "ic_menu_settings2"
            menuBottom: true
            onClicked: { menu.close(); menu.settingsRequested("input") }
        }
    }
}

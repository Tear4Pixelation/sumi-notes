import QtQuick
import Sumi

// The pen's width menu, two of the ugui pen toolbar's width editors (pentoolbar.cpp):
//  - "stroke": widthPopup, opened by tapping the preset the pen is on - the width as a number (a step, a
//    typed value) redefines that preset, as an edit with the ugui editor open does, and Relative size
//    switches the unit (setRelativeWidth: it restores the other rendering rather than converting back)
//  - "shapes": the shapes row's lone width (createSingleWidth): the presets, the width, solid/dashed/dotted
//  - "selection": the selection popup's width (createSingleWidth with selectionOnly): the same three, each
//    applied to the selection only (setSelectionWidthText / setSelectionDashStyle do nothing once the
//    toolbar is back on the pen, as ugui's setSingleWidth)
// Every number is the core's: the steps (onStep), the parsing and its percent display, Return on an
//  unedited value (showsPenWidth), so storage is the ugui app's (pen-storage.md).
MenuPanel {
    id: menu

    required property SumiCanvas canvas
    property string mode: "stroke"
    property int presetIndex: -1    // the preset being edited ("stroke"), -1 for none

    readonly property var pen: canvas.pen

    function openFor(toolbar, button, newMode, index) {
        mode = newMode
        presetIndex = index === undefined ? -1 : index
        openUnder(toolbar, button)
    }

    // preview bar of a width among the presets (relative to each other, Tokens.penPreviewLine)
    function presetBar(width) {
        return Tokens.penPreviewLine(width, Tokens.presetWidths(menu.pen.presets))
    }

    // the presets: a tap sets the pen; with the editor on a preset, editing moves to the one tapped
    MenuSegment {
        first: true
        label: menu.presetIndex >= 0 ? qsTr("Preset %1").arg(menu.presetIndex + 1) : qsTr("Width")
        Row {
            x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
            spacing: Tokens.buttonSpacing
            bottomPadding: Tokens.menuGroupPadding
            Repeater {
                model: menu.pen.presets || []
                BarButton {
                    required property var modelData
                    required property int index
                    lineWidth: menu.presetBar(modelData.width)
                    selected: menu.canvas.penWidthSelected === index
                    tooltip: Tooltips.penWidth(menu.canvas, modelData.width, !!menu.pen.relative)
                    onClicked: {
                        menu.canvas.penWidthSelected = index
                        if (menu.presetIndex >= 0)
                            menu.presetIndex = index
                    }
                }
            }
        }
    }

    MenuFieldSegment {
        StepperField {
            label: menu.pen.widthLabel || ""
            valueText: menu.pen.widthText || ""
            onStepped: steps => menu.mode === "selection" ? menu.canvas.stepSelectionWidth(steps)
                : menu.canvas.stepPenWidth(steps, menu.presetIndex)
            onEdited: text => menu.mode === "selection" ? menu.canvas.setSelectionWidthText(text)
                : menu.canvas.setPenWidthText(text, menu.presetIndex)
        }
    }

    // Relative size: the pen's unit (a selection's width has none)
    MenuSegment {
        visible: menu.mode === "stroke" && !!menu.pen.penMode
        last: true
        MenuCheckRow {
            width: parent.width
            text: qsTr("Relative size")
            checkable: true
            checked: !!menu.pen.relative
            menuBottom: true
            onClicked: menu.canvas.setPenWidthRelative(!menu.pen.relative)
        }
    }

    // the line style (the shapes row's width popup)
    MenuSegment {
        visible: menu.mode === "shapes" || menu.mode === "selection"
        last: true
        label: qsTr("Line")
        Row {
            x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
            spacing: Tokens.buttonSpacing
            bottomPadding: Tokens.menuGroupPadding
            Repeater {
                model: 3   // ScribblePen::DASH_SOLID, DASH_DASHED, DASH_DOTTED
                BarButton {
                    required property int index
                    lineWidth: Tokens.lineStyleWidth
                    dashStyle: index
                    selected: (menu.mode === "selection" ? menu.canvas.selection.dashStyle : menu.pen.dashStyle) === index
                    tooltip: menu.canvas.translate(["Solid", "Dashed", "Dotted"][index])
                    onClicked: menu.mode === "selection" ? menu.canvas.setSelectionDashStyle(index)
                        : menu.canvas.setPenDashStyle(index)
                }
            }
        }
    }
}

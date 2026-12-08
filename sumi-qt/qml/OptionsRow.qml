import QtQuick
import Sumi

// The quick settings of the tool in hand: the ugui options rows (mainwindow.cpp, createToolBars) as one
//  connected toolbar under the tools.  The draw tools get the swatches and thickness presets; the others
//  their submodes (actions: one of them is on) and toggles (the "toggle:" names of qthost_api.h).
// The ugui rows' help, settings and colour "+" buttons have no Qt version yet.
ToolbarSegment {
    id: options

    required property SumiCanvas canvas
    // "stroke", "erase", "select", "shapes", "insertSpace", or "" for a tool without options
    property string mode: ""

    readonly property var entriesByMode: ({
        erase: [
            { name: "toggle:eraseStroke", icon: "ic_menu_toggle_erase_stroke" },
            { name: "toggle:eraseRuled", icon: "ic_menu_toggle_ruled" },
            { divider: true },
            { name: "toggle:eraseSwitchBack", icon: "ic_menu_switch_back" } ],
        select: [
            { name: "actionLasso_Select", icon: "ic_menu_select_lasso" },
            { name: "actionRect_Select", icon: "ic_menu_select" },
            { name: "actionRuled_Select", icon: "ic_menu_select_ruled" },
            { name: "actionPath_Select", icon: "ic_menu_select_path" },
            { divider: true },
            { name: "toggle:selectTouching", icon: "ic_menu_toggle_select_touch" },
            { name: "toggle:selectSwitchBack", icon: "ic_menu_switch_back" } ],
        shapes: [
            { name: "actionShape_line", icon: "ic_menu_shape_line" },
            { name: "actionShape_box", icon: "ic_menu_shape_box" },
            { name: "actionShape_ellipse", icon: "ic_menu_shape_ellipse" },
            { name: "actionShape_polyline", icon: "ic_menu_shape_polyline" },
            { name: "actionShape_fitpoly", icon: "ic_menu_shape_fitpoly" },
            { name: "actionRulingRegion", icon: "ic_menu_toggle_ruled" },
            { divider: true },
            { name: "toggle:shapeHeadStart", icon: "ic_menu_shape_head_start" },
            { name: "toggle:shapeHeadEnd", icon: "ic_menu_shape_head_end" },
            { name: "toggle:shapeRounded", icon: "ic_menu_shape_rounded" } ],
        insertSpace: [
            { name: "actionInsert_Space_Vert", icon: "ic_menu_insert_space" },
            { name: "actionRuled_Insert_Space", icon: "ic_menu_insert_space_ruled" },
            { divider: true },
            { name: "toggle:insSpaceSkipLines", icon: "ic_menu_toggle_skip_lines" },
            { name: "toggle:insSpaceSwitchBack", icon: "ic_menu_switch_back" } ]
    })

    Repeater {
        model: options.mode === "stroke" ? options.canvas.swatches : []
        BarButton {
            required property color modelData
            swatch: modelData
            selected: Qt.colorEqual(modelData, options.canvas.penColor)
            onClicked: options.canvas.penColor = modelData
        }
    }

    Divider { visible: options.mode === "stroke" }

    Repeater {
        model: options.mode === "stroke" ? options.canvas.penWidthCount : 0
        BarButton {
            required property int index
            lineWidth: Tokens.presetLineWidths[Math.min(index, Tokens.presetLineWidths.length - 1)]
            selected: options.canvas.penWidthSelected === index
            onClicked: options.canvas.penWidthSelected = index
        }
    }

    Repeater {
        model: options.entriesByMode[options.mode] || []
        Item {
            id: slot
            required property var modelData
            implicitWidth: modelData.divider ? divider.implicitWidth : button.implicitWidth
            implicitHeight: Tokens.buttonSize

            Divider {
                id: divider
                visible: !!slot.modelData.divider
                anchors.centerIn: parent
            }
            BarButton {
                id: button
                visible: !slot.modelData.divider
                anchors.centerIn: parent
                icon: slot.modelData.icon || ""
                selected: command.checked
                enabled: command.enabled
                onClicked: command.trigger()
            }
            CoreAction { id: command; canvas: options.canvas; name: slot.modelData.name || "" }
        }
    }

    // a hairline between groups of buttons, in the space of one button gap on either side
    component Divider: Item {
        implicitWidth: 1 + 2 * Tokens.buttonSpacing
        implicitHeight: Tokens.buttonSize
        Rectangle {
            anchors.centerIn: parent
            width: 1
            height: Tokens.dividerHeight
            color: Tokens.toolbarDivider
        }
    }
}

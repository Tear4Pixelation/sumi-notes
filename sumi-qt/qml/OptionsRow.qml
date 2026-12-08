import QtQuick
import Sumi

// The quick settings of the tool in hand: the ugui options rows (mainwindow.cpp, createToolBars) as one
//  connected toolbar under the tools.  The draw tools get the swatches and thickness presets; the others
//  their submodes (actions: one of them is on) and toggles (the "toggle:" names of qthost_api.h).
// The draw tools' row is the ugui pen toolbar's: swatches with Add Color and their edit menu (ColorMenu),
//  presets with their width editor (PenWidthMenu), Center on Line for the marker and tape, and More
//  (PenOptionsMenu); the shapes row adds the pen's colour and width.  The ugui rows' help button has no Qt
//  version.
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

    readonly property var pen: canvas.pen
    readonly property bool stroke: mode === "stroke"
    function presetBar(preview) {
        return Tokens.presetLineMin + (Tokens.presetLineMax - Tokens.presetLineMin) * Math.sqrt(Math.max(0, Math.min(1, preview || 0)))
    }
    signal settingsRequested(string pageId)

    // the swatches: a tap picks one; the one the pen is on, tapped again, opens its edit menu (the ugui
    //  row's selectColor), as does a right click or long press on any of them (the ugui context menu)
    Repeater {
        model: options.stroke ? options.canvas.swatches : []
        BarButton {
            id: swatchButton
            required property color modelData
            required property int index
            swatch: modelData
            selected: Qt.colorEqual(modelData, options.canvas.penColor)
            hasSecondary: true
            onClicked: {
                if (selected)
                    colorMenu.openFor(options, swatchButton, "edit", index)
                else
                    options.canvas.pickSwatch(index)
            }
            onSecondaryClicked: colorMenu.openFor(options, swatchButton, "edit", index)
        }
    }
    // Add Color: the theme's colours, or a custom one
    BarButton {
        id: addColorButton
        visible: options.stroke
        icon: "ic_menu_plus"
        selected: colorMenu.visible && colorMenu.mode === "add"
        onClicked: colorMenu.openFor(options, addColorButton, "add")
    }

    Divider { visible: options.stroke }

    // the presets: a tap sets the width; the one the pen is on, tapped again, opens the width editor on it
    Repeater {
        model: options.stroke ? (options.pen.presets || []) : []
        BarButton {
            id: presetButton
            required property var modelData
            required property int index
            lineWidth: options.presetBar(modelData.preview)
            selected: options.canvas.penWidthSelected === index
            onClicked: {
                if (selected)
                    widthMenu.openFor(options, presetButton, "stroke", index)
                else
                    options.canvas.penWidthSelected = index
            }
        }
    }
    // the marker's and the tape's Center on Line, on the row as in ugui; its offset is in More
    BarButton {
        visible: options.stroke && !!options.pen.centerOffered
        icon: "ic_menu_toggle_ruled"
        selected: !!options.pen.centerOnLine
        hasSecondary: true
        onClicked: options.canvas.setPenCenterOnLine(!options.pen.centerOnLine)
        onSecondaryClicked: optionsMenu.openUnder(options, moreButton)
    }

    BarButton {
        id: moreButton
        visible: options.stroke
        icon: "ic_menu_overflow"
        selected: optionsMenu.visible
        onClicked: optionsMenu.openUnder(options, moreButton)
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

    // the shapes row's colour and width (ugui's createSingleSwatch / createSingleWidth): the pen's
    Divider { visible: options.mode === "shapes" }
    BarButton {
        id: shapeColorButton
        visible: options.mode === "shapes"
        swatch: options.canvas.penColor
        onClicked: colorMenu.openFor(options, shapeColorButton, "pen")
    }
    BarButton {
        id: shapeWidthButton
        visible: options.mode === "shapes"
        lineWidth: options.presetBar(options.pen.widthPreview)
        dashStyle: options.pen.dashStyle || 0
        onClicked: widthMenu.openFor(options, shapeWidthButton, "shapes", -1)
    }

    ColorMenu { id: colorMenu; canvas: options.canvas }
    PenWidthMenu { id: widthMenu; canvas: options.canvas }
    PenOptionsMenu {
        id: optionsMenu
        canvas: options.canvas
        onSettingsRequested: pageId => options.settingsRequested(pageId)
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

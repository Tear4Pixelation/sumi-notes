import QtQuick
import Sumi

// The quick settings of the tool in hand: the ugui options rows (mainwindow.cpp, createToolBars) as one
//  connected toolbar under the tools.  The draw tools get the swatches and thickness presets; the others
//  their submodes (actions: one of them is on) and toggles (the "toggle:" names of qthost_api.h).
// The draw tools' row is the ugui pen toolbar's: swatches with Add Color and their edit menu (ColorMenu),
//  presets with their width editor (PenWidthMenu), Center on Line for the marker and tape, and More
//  (PenOptionsMenu); the shapes row adds the pen's colour and width.
// Help, as ugui's rows have it: every button has a hover tooltip (an action's from the core, a toggle's
//  ugui setupTooltip words in `tip`), and the row ends in a Help button (ugui's createHelpButton) whose
//  popup lists each item with this row's icon, its name and what it does - ugui's help text (`title`,
//  `desc`), translated through the core, reworded only where the Qt row differs (its icons, no Close).
ToolbarSegment {
    id: options

    required property SumiCanvas canvas
    // "stroke", "erase", "select", "shapes", "insertSpace", or "" for a tool without options
    property string mode: ""

    readonly property var entriesByMode: ({
        erase: [
            { name: "toggle:eraseStroke", icon: "ic_menu_toggle_erase_stroke", tip: "Erase whole strokes",
              title: "Erase Whole Strokes", desc: "Removes an entire stroke instead of just the part you touch." },
            { name: "toggle:eraseRuled", icon: "ic_menu_toggle_ruled", tip: "Erase along ruling",
              title: "Ruled Eraser", desc: "Constrains erasing to the ruled lines; use in the margin to erase whole lines." },
            { divider: true },
            { name: "toggle:eraseSwitchBack", icon: "ic_menu_switch_back", tip: "Return to previous tool after erasing",
              title: "Switch Back", desc: "Returns to the previous tool after one erase." } ],
        select: [
            { name: "actionLasso_Select", icon: "ic_menu_select_lasso",
              title: "Lasso Select", desc: "Selects everything inside a freehand path." },
            { name: "actionRect_Select", icon: "ic_menu_select",
              title: "Rect Select", desc: "Selects everything inside a rectangle you drag." },
            { name: "actionRuled_Select", icon: "ic_menu_select_ruled",
              title: "Ruled Select", desc: "Selects handwritten text; use in the margin to select whole lines." },
            { name: "actionPath_Select", icon: "ic_menu_select_path",
              title: "Path Select", desc: "Selects the strokes crossed by a freehand path." },
            { divider: true },
            { name: "toggle:selectTouching", icon: "ic_menu_toggle_select_touch",
              tip: "Select everything the selection touches, not only what is inside it",
              title: "Select Touching", desc: "Lasso, rect and ruled select take everything they touch, not only what lies entirely inside." },
            { name: "toggle:selectSwitchBack", icon: "ic_menu_switch_back", tip: "Return to previous tool after selecting",
              title: "Switch Back", desc: "Returns to the previous tool after one selection." },
            // keyboard-only in ugui (Ctrl+A, Ctrl+Shift+P): here where selecting is
            { divider: true },
            { name: "actionSelect_All", icon: "ic_menu_select_all",
              title: "Select All", desc: "Selects everything on the page; with Select Pages on, every page." },
            { name: "actionSelect_Pages", icon: "ic_menu_pagesel",
              title: "Select Pages", desc: "Selects whole pages: tap pages to pick them, then move, copy or delete them like a selection. Tap again to leave." } ],
        shapes: [
            { name: "actionShape_line", icon: "ic_menu_shape_line", title: "Line", desc: "Drag to draw a straight line." },
            { name: "actionShape_box", icon: "ic_menu_shape_box", title: "Box", desc: "Drag to draw a rectangle." },
            { name: "actionShape_ellipse", icon: "ic_menu_shape_ellipse", title: "Ellipse", desc: "Drag to draw an ellipse." },
            { name: "actionShape_polyline", icon: "ic_menu_shape_polyline",
              title: "Polyline", desc: "Tap to place points; tap the last point to finish, the first to close." },
            { name: "actionShape_fitpoly", icon: "ic_menu_shape_fitpoly",
              title: "Curve", desc: "A smooth curve through your points; drag the red handle to trade smoothness for following them exactly." },
            { name: "actionRulingRegion", icon: "ic_menu_toggle_ruled",
              title: "Paper Patch", desc: "Drag a box with its own paper - lined, squared or dotted. Writing inside it follows its lines. Select it with the ... button in its corner." },
            { divider: true },
            { name: "toggle:shapeHeadStart", icon: "ic_menu_shape_head_start", tip: "Arrowhead at the start",
              title: "Start Arrowhead", desc: "Puts an arrowhead on the start. Edits the selected shape if there is one." },
            { name: "toggle:shapeHeadEnd", icon: "ic_menu_shape_head_end", tip: "Arrowhead at the end",
              title: "End Arrowhead", desc: "Puts an arrowhead on the end. A line with an end arrowhead is an arrow." },
            { name: "toggle:shapeRounded", icon: "ic_menu_shape_rounded", tip: "Round off the corners",
              title: "Rounded Corners", desc: "Rounds the corners of a box or polyline; drag the red handle to set the radius." } ],
        insertSpace: [
            { name: "actionInsert_Space_Vert", icon: "ic_menu_insert_space",
              title: "Insert Space", desc: "Drags everything below the line you draw up or down." },
            { name: "actionRuled_Insert_Space", icon: "ic_menu_insert_space_ruled",
              title: "Ruled Insert Space", desc: "Drag down to move everything after where you press down by whole lines: pressed near a rule line or in the margin it moves whole lines, pressed inside a line the rest of that line starts a new one. Drag right to push the rest of the line right (or left to pull it back) and reflow handwritten text. A drag that is mostly one way only goes that way; drag diagonally to do both." },
            { divider: true },
            { name: "toggle:insSpaceSkipLines", icon: "ic_menu_toggle_skip_lines",
              tip: "Text is written on every second line: move and reflow by text lines",
              title: "Skip Lines", desc: "For text written on every second line: the line you press on and every second line from it are text lines, so Ruled Insert Space moves and reflows two lines at a time. Nothing above the line you press on moves." },
            { name: "toggle:insSpaceSwitchBack", icon: "ic_menu_switch_back", tip: "Return to previous tool after inserting space",
              title: "Switch Back", desc: "Returns to the previous tool after inserting space once." } ]
    })

    // the Help popup's list for the row shown: the pen row's items as this row draws them (ugui's pen
    //  toolbar help, reworded where the Qt row differs: Add Color is a plus, Pen Settings sits in More, the
    //  row has no Close - tapping the tool again hides it - so ugui's Close entry is left out), the shapes
    //  row's colour and width after its own entries
    readonly property var helpEntries: {
        if (stroke) {
            const penEntries = [
                { swatch: canvas.penColor, title: "Color",
                  desc: "Tap a saved color to draw with it; tap the selected one again, or long press any, to edit it." },
                { icon: "ic_menu_plus", title: "Add Color", desc: "Adds the current color to the saved colors." },
                { lineWidth: Tokens.presetLineMax, title: "Thickness",
                  desc: "Sets stroke width; tap the selected preset again to edit its value." } ]
            if (pen.centerOffered)
                penEntries.push({ icon: "ic_menu_toggle_ruled", title: "Center on Line",
                    desc: "Marker and tape: draws a straight line along the middle of the ruled line you start in. Long press to shift it up or down." })
            if (highlighterActive)
                penEntries.push({ icon: "ic_menu_highlight", title: "Highlighter Opacity",
                    desc: "How strongly highlighter strokes color the paper. Applies to every highlighter stroke, new and old, and is the same setting as in Settings." })
            penEntries.push({ icon: "ic_menu_overflow", title: "More Options",
                desc: "Pen tip, pressure, snap strokes to the grid or draw straight lines, and the pen settings." })
            return penEntries
        }
        const modeEntries = (entriesByMode[mode] || []).filter(entry => !entry.divider)
        if (mode === "shapes")
            return modeEntries.concat([
                { swatch: canvas.penColor, title: "Color",
                  desc: "The pen's color, which shapes are drawn in. Recolors the selected shape if there is one." },
                { lineWidth: Tokens.presetLineMax, title: "Width",
                  desc: "The pen's width and line style (solid, dashed or dotted), which shapes are drawn with. Changes the selected shape if there is one." } ])
        return modeEntries
    }

    readonly property var pen: canvas.pen
    readonly property bool stroke: mode === "stroke"
    readonly property bool highlighterActive: stroke && canvas.tool === SumiCanvas.Highlighter
    // preview bar of a width among the presets (relative to each other, Tokens.penPreviewLine)
    function presetBar(width) {
        return Tokens.penPreviewLine(width, Tokens.presetWidths(options.pen.presets))
    }
    signal settingsRequested(string pageId)

    // the phone layout (user decision 2026-12-11): the pen's colour as one swatch, which opens the saved
    //  colours (QuickSettingsMenu "colors"; the shapes row's swatch: the colour menu, as on the wide row), and
    //  an options button opening everything else as one vertical menu (QuickSettingsMenu "options")
    property bool compact: false
    readonly property bool full: !compact
    BarButton {
        id: compactSwatch
        visible: options.compact && (options.stroke || options.mode === "shapes")
        swatch: options.canvas.penColor
        tooltip: options.canvas.translate("Color")
        selected: quickMenu.visible && quickMenu.section === "colors"
        onClicked: {
            if (options.stroke)
                quickMenu.toggle("colors", compactSwatch)
            else
                colorMenu.openFor(options, compactSwatch, "pen")
        }
    }
    BarButton {
        id: compactOptionsButton
        visible: options.compact && options.mode !== ""
        icon: "ic_menu_settings2"
        tooltip: options.canvas.translate("Options")
        selected: quickMenu.visible && quickMenu.section === "options"
        onClicked: quickMenu.toggle("options", compactOptionsButton)
    }
    QuickSettingsMenu {
        id: quickMenu
        row: options
    }
    // the menus the phone's QuickSettingsMenu opens, under this row at `button`
    function openColorMenu(button, colorMode, index) { colorMenu.openFor(options, button, colorMode, index) }
    function openWidthMenu(button, widthMode, index) { widthMenu.openFor(options, button, widthMode, index) }
    function openPenOptions(button) { optionsMenu.openUnder(options, button) }
    function toggleHelp(button) { helpPopup.toggleUnder(options, button) }

    // the swatches: a tap picks one; the one the pen is on, tapped again, opens its edit menu (the ugui
    //  row's selectColor), as does a right click or long press on any of them (the ugui context menu)
    Repeater {
        model: options.stroke && options.full ? options.canvas.swatches : []
        BarButton {
            id: swatchButton
            required property color modelData
            required property int index
            swatch: modelData
            selected: Qt.colorEqual(modelData, options.canvas.penColor)
            // ugui: the colour's hex, and "Edit" for the right click
            tooltip: modelData.toString().toUpperCase() + "\n" + options.canvas.translate("Edit")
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
        visible: options.stroke && options.full
        icon: "ic_menu_plus"
        tooltip: options.canvas.translate("Add Color")
        selected: colorMenu.visible && colorMenu.mode === "add"
        onClicked: colorMenu.openFor(options, addColorButton, "add")
    }

    Divider { visible: options.stroke && options.full }

    // the presets: a tap sets the width; the one the pen is on, tapped again, opens the width editor on it
    Repeater {
        model: options.stroke && options.full ? (options.pen.presets || []) : []
        BarButton {
            id: presetButton
            required property var modelData
            required property int index
            lineWidth: options.presetBar(modelData.width)
            selected: options.canvas.penWidthSelected === index
            tooltip: Tooltips.penWidth(options.canvas, modelData.width, !!options.pen.relative)
                + "\n" + options.canvas.translate("Edit")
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
        visible: options.stroke && options.full && !!options.pen.centerOffered
        icon: "ic_menu_toggle_ruled"
        tooltip: options.canvas.translate("Draw along the middle of the ruled line") + "\n"
            + options.canvas.translate("Long press to offset")
        selected: !!options.pen.centerOnLine
        hasSecondary: true
        onClicked: options.canvas.setPenCenterOnLine(!options.pen.centerOnLine)
        onSecondaryClicked: optionsMenu.openUnder(options, moreButton)
    }

    // the highlighter's opacity (the global preference), only with the highlighter in hand
    Divider { visible: options.highlighterActive && options.full }
    HighlighterOpacityControl {
        visible: options.highlighterActive && options.full
        canvas: options.canvas
    }

    BarButton {
        id: moreButton
        visible: options.stroke && options.full
        icon: "ic_menu_overflow"
        tooltip: options.canvas.translate("More Options")
        selected: optionsMenu.visible
        onClicked: optionsMenu.openUnder(options, moreButton)
    }

    Repeater {
        model: options.full ? options.entriesByMode[options.mode] || [] : []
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
                // an action's own tooltip (its title when it has none); a toggle has neither: ugui's words
                tooltip: slot.modelData.tip ? options.canvas.translate(slot.modelData.tip) : command.tooltip
                shortcut: command.shortcut
                onClicked: command.trigger()
            }
            CoreAction { id: command; canvas: options.canvas; name: slot.modelData.name || "" }
        }
    }

    // the shapes row's colour and width (ugui's createSingleSwatch / createSingleWidth): the pen's
    Divider { visible: options.mode === "shapes" && options.full }
    BarButton {
        id: shapeColorButton
        visible: options.mode === "shapes" && options.full
        swatch: options.canvas.penColor
        tooltip: options.canvas.translate("Color")
        onClicked: colorMenu.openFor(options, shapeColorButton, "pen")
    }
    BarButton {
        id: shapeWidthButton
        visible: options.mode === "shapes" && options.full
        lineWidth: options.presetBar(options.pen.width)
        dashStyle: options.pen.dashStyle || 0
        tooltip: options.canvas.translate("Width")
        onClicked: widthMenu.openFor(options, shapeWidthButton, "shapes", -1)
    }

    // Help (ugui's createHelpButton): the row's items explained, at the end of every row that has options
    Divider { visible: options.mode !== "" && options.full }
    BarButton {
        id: helpButton
        visible: options.mode !== "" && options.full
        icon: "ic_menu_help"
        tooltip: options.canvas.translate("Help")
        selected: helpPopup.visible
        onClicked: helpPopup.toggleUnder(options, helpButton)
    }
    readonly property bool helpOpen: helpPopup.visible
    HelpPopup {
        id: helpPopup
        canvas: options.canvas
        entries: options.helpEntries
    }
    // the row changing under it (another tool) takes the popup with it
    onModeChanged: { helpPopup.close(); quickMenu.close() }
    onVisibleChanged: if (!visible) { helpPopup.close(); quickMenu.close() }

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

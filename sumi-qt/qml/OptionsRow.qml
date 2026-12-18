import QtQuick
import Sumi

// The quick settings of the tool in hand: the ugui options rows (mainwindow.cpp, createToolBars) as one
//  connected toolbar under the tools.  The draw tools get the swatches and thickness presets; the others
//  their submodes (actions: one of them is on) and toggles (the "toggle:" names of qthost_api.h).
// The draw tools' row is the ugui pen toolbar's: swatches with Add Color and their edit menu (ColorMenu),
//  presets with their width editor (PenWidthMenu), Center on Line for the marker and tape, and More
//  (PenOptionsMenu); the shapes row adds the pen's colour and width.
// Width (user 2026-12-11: "quick settings was wayy too wide"): no row is wider than it was before the
//  Settings restructure - what is set once rather than switched while working (highlighter opacity, Switch
//  Back, Help) sits in the row's More menu, and the eraser's three sizes are one button opening them.
// Help, as ugui's rows have it: every button has a hover tooltip (an action's from the core, a toggle's
//  ugui setupTooltip words in `tip`), and More's Help item (the laser, which has no More: a Help button at
//  the row's end; ugui's createHelpButton) opens a popup listing each item with this row's icon, its name
//  and what it does - ugui's help text (`title`, `desc`), translated through the core, reworded only where
//  the Qt row differs (its icons, no Close).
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
            { name: "toggle:eraseSwitchBack", icon: "ic_menu_switch_back", tip: "Return to previous tool after erasing",
              title: "Switch Back", desc: "Returns to the previous tool after one erase.", inMore: true } ],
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
              title: "Switch Back", desc: "Returns to the previous tool after one selection.", inMore: true },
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
              title: "Switch Back", desc: "Returns to the previous tool after inserting space once.", inMore: true } ]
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
            if (drawLinesOffered)
                penEntries.push({ icon: "ic_menu_shape_line", title: "Draw Lines",
                    desc: "Every stroke becomes a straight line you can adjust afterwards, for diagrams." })
            if (tapeActive)
                penEntries.push({ icon: "ic_menu_tape", title: "Solid Tape",
                    desc: "New strips hide what is under them. Off: new strips are see-through outlines. A tap on a strip flips it either way." })
            if (!laserActive)
                penEntries.push({ icon: "ic_menu_overflow", title: "More Options",
                    desc: tapeActive ? "The line offset for Center on Line, this help, and the pen settings."
                        : highlighterActive ? "Highlighter opacity (every highlighter stroke, new and old: the same setting as in Settings), pen tip, pressure, snap strokes to the grid, this help, and the pen settings."
                        : "Pen tip, pressure, snap strokes to the grid, this help, and the pen settings." })
            return penEntries
        }
        let modeEntries = rowEntries.filter(entry => !entry.divider)
        if (mode === "erase")
            modeEntries = [{ lineWidth: Tokens.presetLineMax, title: "Eraser Size",
                desc: "Small, medium or large: how much the free eraser takes at a time. Tap to pick one." }].concat(modeEntries)
        if (hasToolSettings)
            modeEntries = modeEntries.concat([{ icon: "ic_menu_overflow", title: "More Options",
                desc: (moreEntries.length > 0 ? "Switch Back, this" : "This")
                    + " tool's settings (the same as in Settings > Tools), and this help." }])
        if (mode === "shapes")
            return modeEntries.concat([
                { swatch: canvas.penColor, title: "Color",
                  desc: "The pen's color, which shapes are drawn in. Recolors the selected shape if there is one." },
                { lineWidth: Tokens.presetLineMax, title: "Width",
                  desc: "The pen's width and line style (solid, dashed or dotted), which shapes are drawn with. Changes the selected shape if there is one." } ])
        return modeEntries
    }

    // the Settings rows each tool's own More button offers (ToolSettingsMenu), and the Settings page it links to
    readonly property var toolSettingKeys: ({
        erase: ["eraseOnImage"],
        select: ["popupToolbar", "simpleLasso"],
        shapes: ["holdForShape", "straightenLines", "shapeEditAfterDraw"],
        insertSpace: ["reflow", "insSpaceErase"]
    })
    readonly property bool hasToolSettings: !!toolSettingKeys[mode]
    // the mode's entries on the row itself, and the ones its More menu holds instead (Switch Back: set once,
    //  not switched while working) - the rows are kept no wider than before the Settings restructure
    readonly property var rowEntries: (entriesByMode[mode] || []).filter(entry => !entry.inMore)
    readonly property var moreEntries: (entriesByMode[mode] || []).filter(entry => !!entry.inMore)
    // a row with a More button has Help in that menu rather than on the row (width); the laser keeps its own
    readonly property bool hasMore: (stroke && !laserActive) || hasToolSettings
    // the button a More menu was opened from, for the Help popup it opens in turn
    property Item menuAnchor: null
    function openToolMenu(button) {
        menuAnchor = button
        toolMenu.openFor(options, button, toolSettingKeys[mode], moreEntries, "tools")
    }

    // config values the row shows that are not pen state: re-read after any pref write
    property int prefRevision: 0
    Connections {
        target: options.canvas
        function onPrefsChanged() { options.prefRevision++ }
    }
    // the eraser's three sizes (radii) and the one in use; new tape strips solid or see-through
    //  (prefRevision in an expression: a bare statement is optimized away and the binding never re-evaluates)
    readonly property var eraserRadii: prefRevision >= 0 && canvas.ready ? canvas.eraserWidths() : []
    readonly property int eraserWidthIndex: prefRevision >= 0 && canvas.ready ? canvas.eraserWidth() : 1
    readonly property bool tapeSolid: prefRevision >= 0 && canvas.ready && !!canvas.prefValue("tapeSolid", "bool")
    function setTapeSolid(solid) { canvas.setPref("tapeSolid", "bool", solid) }

    readonly property var pen: canvas.pen
    readonly property bool stroke: mode === "stroke"
    // pen.drawTool (ScribbleMode::DRAWTOOL_*): 0 pen, 1 marker, 2 laser, 3 tape
    readonly property bool laserActive: stroke && pen.drawTool === 2
    readonly property bool tapeActive: stroke && pen.drawTool === 3
    // Draw Lines on the row itself for the pen and the marker (students toggle it for diagrams); it was in More
    readonly property bool drawLinesOffered: stroke && (pen.drawTool === 0 || pen.drawTool === 1)
    readonly property bool highlighterActive: stroke && canvas.tool === SumiCanvas.Highlighter
    // preview bar of a width among the presets (relative to each other, Tokens.penPreviewLine)
    function presetBar(width) {
        return Tokens.penPreviewLine(width, Tokens.presetWidths(options.pen.presets))
    }
    signal settingsRequested(string pageId)

    // the phone layout (user decisions 2026-12-11, 2026-12-18): the row keeps what fits in `availableWidth`
    //  and one options button (end of the row) opens the rest as one vertical menu (QuickSettingsMenu).  What
    //  stays goes by priority, not row order (user 2026-12-18): the pen's row keeps 1. a colour (always, even
    //  when nothing else fits), 2. a thickness, 3. colours and thicknesses taken in turn up to three each,
    //  4. the other settings (Center on Line, Draw Lines, Solid Tape, More / Help), then the remaining
    //  thicknesses, 5. the remaining swatches and Add Color.  The colour and thickness the pen is on rank first,
    //  so they are the ones kept.  The shapes row keeps its colour (always) and width first, the other rows go
    //  in row order.  Kept items stay in row order.  Counted from tokens, never live widths (a pressed
    //  button's spring would make the count oscillate, as FloatingToolbar's tool collapse notes).
    property bool compact: false
    readonly property bool full: !compact
    property real availableWidth: Number.POSITIVE_INFINITY

    // every item the row can show: `groups` maps its key to its group (dividers sit between groups), `rowOrder`
    //  lists the keys as the row lays them out, `ranked` in the order they stay on the row in
    readonly property int selectedSwatch: {
        const swatches = canvas.swatches || []
        for (let i = 0; i < swatches.length; ++i) {
            if (Qt.colorEqual(swatches[i], canvas.penColor))
                return i
        }
        return -1
    }
    // the group each rowEntries index is in (dividers: the group after them), after `entryGroupBase`
    readonly property int entryGroupBase: mode === "erase" ? 1 : 0
    readonly property var entryGroups: {
        const result = []
        let group = entryGroupBase
        for (const entry of rowEntries) {
            if (entry.divider)
                ++group
            result.push(group)
        }
        return result
    }
    function entryKey(entry) { return "entry:" + entry.name }
    readonly property var collapseItems: {
        const groups = {}
        const rowOrder = []
        const ranked = []
        function add(key, group) {
            groups[key] = group
            rowOrder.push(key)
        }
        // [selected, the rest in order]: the one in use ranks first
        function selectedFirst(count, selected) {
            const order = []
            if (selected >= 0 && selected < count)
                order.push(selected)
            for (let i = 0; i < count; ++i) {
                if (i !== selected)
                    order.push(i)
            }
            return order
        }
        if (stroke) {
            const swatchCount = (canvas.swatches || []).length
            const presetCount = (pen.presets || []).length
            for (let i = 0; i < swatchCount; ++i)
                add("swatch:" + i, 0)
            add("add", 0)
            for (let i = 0; i < presetCount; ++i)
                add("preset:" + i, 1)
            const others = []
            if (pen.centerOffered)
                others.push("center")
            if (drawLinesOffered)
                others.push("drawLines")
            if (tapeActive)
                others.push("tapeSolid")
            if (!laserActive)
                others.push("more")
            for (const key of others)
                add(key, 1)
            if (!hasMore)
                add("help", 2)

            const colors = selectedFirst(swatchCount, selectedSwatch).map(i => "swatch:" + i)
            const widths = selectedFirst(presetCount, canvas.penWidthSelected).map(i => "preset:" + i)
            for (let i = 0; i < 3; ++i) {
                if (i < colors.length)
                    ranked.push(colors[i])
                if (i < widths.length)
                    ranked.push(widths[i])
            }
            for (const key of others)
                ranked.push(key)
            if (!hasMore)
                ranked.push("help")
            for (const key of widths.slice(3))
                ranked.push(key)
            for (const key of colors.slice(3))
                ranked.push(key)
            ranked.push("add")
        } else if (mode !== "") {
            if (mode === "erase")
                add("eraserSize", 0)
            rowEntries.forEach((entry, index) => {
                if (!entry.divider)
                    add(entryKey(entry), entryGroups[index])
            })
            const lastEntryGroup = entryGroups.length > 0 ? entryGroups[entryGroups.length - 1] : entryGroupBase
            const shapeGroup = lastEntryGroup + 1
            if (mode === "shapes") {
                add("shapeColor", shapeGroup)
                add("shapeWidth", shapeGroup)
            }
            if (hasToolSettings)
                add("toolMore", mode === "shapes" ? shapeGroup : lastEntryGroup)
            if (!hasMore)
                add("help", shapeGroup + 1)
            if (mode === "shapes")
                ranked.push("shapeColor", "shapeWidth")
            for (const key of rowOrder) {
                if (!ranked.includes(key))
                    ranked.push(key)
            }
        }
        return { groups: groups, rowOrder: rowOrder, ranked: ranked }
    }
    // the width a row of these keys takes, with the options button when `withOverflow`
    function rowWidthFor(keys, withOverflow) {
        const groupsUsed = []
        for (const key of keys) {
            const group = collapseItems.groups[key]
            if (!groupsUsed.includes(group))
                groupsUsed.push(group)
        }
        const dividers = Math.max(0, groupsUsed.length - 1)
        // a Divider is 1 + 2 * spacing wide, and the row's spacing comes once more beside it
        return Tokens.toolbarWidthFor(keys.length + (withOverflow ? 1 : 0))
            + dividers * (1 + 3 * Tokens.buttonSpacing)
    }
    // the keys on the row (all of them unless compact)
    readonly property var shownKeys: {
        const items = collapseItems
        if (!compact || rowWidthFor(items.rowOrder, false) <= availableWidth)
            return items.rowOrder
        const kept = []
        for (const key of items.ranked) {
            if (rowWidthFor(kept.concat([key]), true) > availableWidth)
                break
            kept.push(key)
        }
        // a colour always stays: the pen's and the shapes' rows rank it first
        if (kept.length === 0 && items.ranked.length > 0 && (stroke || mode === "shapes"))
            kept.push(items.ranked[0])
        return kept
    }
    readonly property bool collapsed: shownKeys.length < collapseItems.rowOrder.length
    function shows(key) { return shownKeys.includes(key) }
    // a divider before `group`: on the wide row as it always was, on the phone only where items of
    //  its own and an earlier group are both kept; `modeHasIt` is the wide row's condition
    function dividerShown(group, modeHasIt) {
        if (!modeHasIt)
            return false
        if (full)
            return true
        let before = false
        let after = false
        for (const key of shownKeys) {
            if (collapseItems.groups[key] < group)
                before = true
            else
                after = true
        }
        return before && after
    }

    QuickSettingsMenu {
        id: quickMenu
        row: options
    }
    // the menus the phone's QuickSettingsMenu opens, under this row at `button`
    function openColorMenu(button, colorMode, index) { colorMenu.openFor(options, button, colorMode, index) }
    function openWidthMenu(button, widthMode, index) { widthMenu.openFor(options, button, widthMode, index) }
    function openPenOptions(button) {
        menuAnchor = button
        optionsMenu.openUnder(options, button)
    }
    function toggleHelp(button) { helpPopup.toggleUnder(options, button) }

    // the swatches: a tap picks one; the one the pen is on, tapped again, opens its edit menu (the ugui
    //  row's selectColor), as does a right click or long press on any of them (the ugui context menu)
    Repeater {
        model: options.stroke ? options.canvas.swatches : []
        BarButton {
            id: swatchButton
            required property color modelData
            required property int index
            visible: options.shows("swatch:" + index)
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
        visible: options.stroke && options.shows("add")
        icon: "ic_menu_plus"
        tooltip: options.canvas.translate("Add Color")
        selected: colorMenu.visible && colorMenu.mode === "add"
        onClicked: colorMenu.openFor(options, addColorButton, "add")
    }

    Divider { visible: options.dividerShown(1, options.stroke) }

    // the presets: a tap sets the width; the one the pen is on, tapped again, opens the width editor on it
    Repeater {
        model: options.stroke ? (options.pen.presets || []) : []
        BarButton {
            id: presetButton
            required property var modelData
            required property int index
            visible: options.shows("preset:" + index)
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
        visible: options.stroke && !!options.pen.centerOffered && options.shows("center")
        icon: "ic_menu_toggle_ruled"
        tooltip: options.canvas.translate("Draw along the middle of the ruled line") + "\n"
            + options.canvas.translate("Long press to offset")
        selected: !!options.pen.centerOnLine
        hasSecondary: true
        onClicked: options.canvas.setPenCenterOnLine(!options.pen.centerOnLine)
        onSecondaryClicked: options.openPenOptions(options.shows("more") ? moreButton : overflowButton)
    }
    BarButton {
        visible: options.drawLinesOffered && options.shows("drawLines")
        icon: "ic_menu_shape_line"
        tooltip: options.canvas.translate("Draw Lines")
        selected: !!options.pen.drawLines
        onClicked: options.canvas.setPenDrawLines(!options.pen.drawLines)
    }
    // the tape: new strips solid or see-through (config tapeSolid); a tap on a strip still flips that strip
    BarButton {
        visible: options.tapeActive && options.shows("tapeSolid")
        icon: "ic_menu_tape"
        tooltip: qsTr("New strips are solid") + "\n" + qsTr("Off: see-through")
        selected: options.tapeSolid
        onClicked: options.setTapeSolid(!options.tapeSolid)
    }

    BarButton {
        id: moreButton
        // the laser has nothing to set beyond colour and width (no pressure, tip or snap on a fading stroke)
        visible: options.stroke && !options.laserActive && options.shows("more")
        icon: "ic_menu_overflow"
        tooltip: options.canvas.translate("More Options")
        selected: optionsMenu.visible
        onClicked: options.openPenOptions(moreButton)
    }

    // the eraser's size: one button showing the size in use (a bar among the three, MainWindow::ERASER_RADII)
    //  that opens the three to pick from - the ugui row's three buttons made the row too wide
    readonly property real eraserRadius: eraserRadii.length > 0 ? eraserRadii[eraserWidthIndex] || 0 : 0
    BarButton {
        id: eraserSizeButton
        visible: options.mode === "erase" && options.shows("eraserSize")
        lineWidth: options.eraserRadii.length > 0 ? Tokens.penPreviewLine(options.eraserRadius, options.eraserRadii) : 0
        selected: eraserSizeMenu.visible
        tooltip: options.canvas.translate("Eraser size: %1").replace("%1", Math.round(2 * options.eraserRadius))
        onClicked: eraserSizeMenu.openUnder(options, eraserSizeButton)
    }
    Divider { visible: options.dividerShown(1, options.mode === "erase") }

    Repeater {
        model: options.rowEntries
        Item {
            id: slot
            required property var modelData
            required property int index
            visible: modelData.divider ? options.dividerShown(options.entryGroups[index], true)
                : options.shows(options.entryKey(modelData))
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
    Divider { visible: options.dividerShown(options.collapseItems.groups["shapeColor"], options.mode === "shapes") }
    BarButton {
        id: shapeColorButton
        visible: options.mode === "shapes" && options.shows("shapeColor")
        swatch: options.canvas.penColor
        tooltip: options.canvas.translate("Color")
        onClicked: colorMenu.openFor(options, shapeColorButton, "pen")
    }
    BarButton {
        id: shapeWidthButton
        visible: options.mode === "shapes" && options.shows("shapeWidth")
        lineWidth: options.presetBar(options.pen.width)
        dashStyle: options.pen.dashStyle || 0
        tooltip: options.canvas.translate("Width")
        onClicked: widthMenu.openFor(options, shapeWidthButton, "shapes", -1)
    }

    // the tool's own settings (ToolSettingsMenu): the Settings rows that belong to it
    BarButton {
        id: toolMoreButton
        visible: options.hasToolSettings && options.shows("toolMore")
        icon: "ic_menu_overflow"
        tooltip: options.canvas.translate("More Options")
        selected: toolMenu.visible
        onClicked: options.openToolMenu(toolMoreButton)
    }

    // Help (ugui's createHelpButton): the row's items explained - in the More menu where the row has one,
    //  else (the laser) at the end of the row
    Divider { visible: options.dividerShown(options.collapseItems.groups["help"], options.mode !== "" && !options.hasMore) }
    BarButton {
        id: helpButton
        visible: options.mode !== "" && !options.hasMore && options.shows("help")
        icon: "ic_menu_help"
        tooltip: options.canvas.translate("Help")
        selected: helpPopup.visible
        onClicked: helpPopup.toggleUnder(options, helpButton)
    }
    // the phone's options button: what did not fit on the row (QuickSettingsMenu)
    BarButton {
        id: overflowButton
        visible: options.collapsed
        icon: "ic_menu_settings2"
        tooltip: options.canvas.translate("Options")
        selected: quickMenu.visible
        onClicked: quickMenu.toggle(overflowButton)
    }
    readonly property bool helpOpen: helpPopup.visible
    HelpPopup {
        id: helpPopup
        canvas: options.canvas
        entries: options.helpEntries
    }
    // the row changing under it (another tool) takes the popup with it
    function closeMenus() {
        helpPopup.close()
        quickMenu.close()
        toolMenu.close()
        optionsMenu.close()
        eraserSizeMenu.close()
    }
    onModeChanged: closeMenus()
    // the phone menu left open across a resize to the wide layout stayed over the wide row
    onCompactChanged: closeMenus()
    onVisibleChanged: if (!visible) closeMenus()

    ColorMenu { id: colorMenu; canvas: options.canvas }
    PenWidthMenu { id: widthMenu; canvas: options.canvas }
    PenOptionsMenu {
        id: optionsMenu
        canvas: options.canvas
        highlighter: options.highlighterActive
        onSettingsRequested: pageId => options.settingsRequested(pageId)
        onHelpRequested: helpPopup.toggleUnder(options, options.menuAnchor || moreButton)
    }
    ToolSettingsMenu {
        id: toolMenu
        canvas: options.canvas
        onSettingsRequested: pageId => options.settingsRequested(pageId)
        onHelpRequested: helpPopup.toggleUnder(options, options.menuAnchor || toolMoreButton)
    }
    // the eraser's three sizes, under its size button; a pick closes it
    MenuPanel {
        id: eraserSizeMenu
        MenuSegment {
            width: implicitWidth
            implicitWidth: sizeButtons.implicitWidth + 2 * Tokens.menuPanelPadding
            first: true
            last: true
            Row {
                id: sizeButtons
                x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
                spacing: Tokens.buttonSpacing
                Repeater {
                    model: options.eraserRadii
                    BarButton {
                        required property real modelData
                        required property int index
                        lineWidth: Tokens.penPreviewLine(modelData, options.eraserRadii)
                        selected: options.eraserWidthIndex === index
                        tooltip: options.canvas.translate("Eraser size: %1").replace("%1", Math.round(2 * modelData))
                        onClicked: {
                            options.canvas.setEraserWidth(index)
                            eraserSizeMenu.close()
                        }
                    }
                }
            }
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

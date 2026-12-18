import QtQuick
import Sumi

// The phone's quick settings (user decisions 2026-12-11, 2026-12-18; docs/agent/qt-spike.md "Phone layout"):
//  the options row keeps what fits (OptionsRow's collapse, by priority) and this menu, opened by the row's
//  options button, holds the rest - vertical, using the height a portrait phone has.  Only what the row
//  does not show is here, each in a segment of its own:
//  - the saved colours not on the row and Add Color, as the wide row's swatches - a tap picks one, the one in
//    use tapped again or any long-pressed edits it (ColorMenu);
//  - the thickness presets not on the row (the one in use tapped again edits it), the eraser's sizes;
//  - the tool's submodes as a choice and its toggles as checkboxes (the wide row's groups, each a segment);
//  - then Center on Line, Draw Lines, Solid Tape, More Options, the shapes' width and Help (only where there is
//    no More: the More menus hold it, as do they the highlighter's opacity and Switch Back), which open the
//    wide row's own menus.
// Every change goes the wide row's way (OptionsRow's canvas calls and CoreActions), so nothing here writes
//  pen state of its own.
MenuPanel {
    id: menu

    required property OptionsRow row
    readonly property SumiCanvas canvas: row.canvas
    // the button that opened it: the menus it opens in turn line up with it
    property Item anchorButton: null

    function toggle(button) {
        if (visible) {
            close()
            return
        }
        anchorButton = button
        openUnder(row, button)
    }

    function hidden(key) { return !row.shows(key) }

    // the segments: the colours, the presets, the row's groups (split where the wide row has a divider), then
    //  the extras - each only with what the row does not show
    readonly property var optionGroups: {
        const groups = []
        if (row.stroke) {
            const swatchCount = (canvas.swatches || []).length
            let colorsHidden = hidden("add")
            for (let i = 0; i < swatchCount && !colorsHidden; ++i)
                colorsHidden = hidden("swatch:" + i)
            if (colorsHidden)
                groups.push({ kind: "colors", entries: [] })
            const presetCount = (row.pen.presets || []).length
            for (let i = 0; i < presetCount; ++i) {
                if (hidden("preset:" + i)) {
                    groups.push({ kind: "presets", entries: [] })
                    break
                }
            }
        }
        if (row.mode === "erase" && hidden("eraserSize"))
            groups.push({ kind: "eraserSizes", entries: [] })
        let current = []
        for (const entry of row.rowEntries) {
            if (entry.divider) {
                if (current.length > 0)
                    groups.push({ kind: "entries", entries: current })
                current = []
            } else if (hidden(row.entryKey(entry)))
                current.push(entry)
        }
        if (current.length > 0)
            groups.push({ kind: "entries", entries: current })
        const extras = []
        if (row.stroke && row.pen.centerOffered && hidden("center"))
            extras.push({ extra: "center", icon: "ic_menu_toggle_ruled", title: "Center on Line" })
        if (row.drawLinesOffered && hidden("drawLines"))
            extras.push({ extra: "drawLines", icon: "ic_menu_shape_line", title: "Draw Lines" })
        if (row.tapeActive && hidden("tapeSolid"))
            extras.push({ extra: "tapeSolid", icon: "ic_menu_tape", title: "Solid Tape" })
        if (row.stroke && !row.laserActive && hidden("more"))
            extras.push({ extra: "more", icon: "ic_menu_overflow", title: "More Options" })
        if (row.hasToolSettings && hidden("toolMore"))
            extras.push({ extra: "toolMore", icon: "ic_menu_overflow", title: "More Options" })
        if (row.mode === "shapes" && hidden("shapeWidth"))
            extras.push({ extra: "width", icon: "ic_menu_shape_line", title: "Width" })
        // Help is in More where there is one, as on the wide row
        if (row.mode !== "" && !row.hasMore && hidden("help"))
            extras.push({ extra: "help", icon: "ic_menu_help", title: "Help" })
        if (extras.length > 0)
            groups.push({ kind: "entries", entries: extras })
        return groups
    }

    function runExtra(extra) {
        if (extra === "center") {
            canvas.setPenCenterOnLine(!row.pen.centerOnLine)
            return
        }
        if (extra === "drawLines") {
            canvas.setPenDrawLines(!row.pen.drawLines)
            return
        }
        if (extra === "tapeSolid") {
            row.setTapeSolid(!row.tapeSolid)
            return
        }
        // the others open a menu of the wide row's, in this one's place
        close()
        if (extra === "more")
            row.openPenOptions(anchorButton)
        else if (extra === "toolMore")
            row.openToolMenu(anchorButton)
        else if (extra === "width")
            row.openWidthMenu(anchorButton, "shapes", -1)
        else if (extra === "help")
            row.toggleHelp(anchorButton)
    }

    // --- options ---
    Repeater {
        model: menu.optionGroups
        MenuSegment {
            id: group
            required property var modelData
            required property int index
            first: index === 0
            last: index === menu.optionGroups.length - 1
            label: modelData.kind === "colors" ? menu.canvas.translate("Color")
                : modelData.kind === "presets" ? menu.canvas.translate("Thickness")
                : modelData.kind === "eraserSizes" ? qsTr("Eraser size") : ""

            // the saved colours the row does not show, and Add Color
            Flow {
                visible: group.modelData.kind === "colors"
                x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
                width: parent.width - 2 * x
                spacing: Tokens.buttonSpacing
                bottomPadding: Tokens.menuGroupPadding
                Repeater {
                    model: group.modelData.kind === "colors" ? menu.canvas.swatches : []
                    BarButton {
                        required property color modelData
                        required property int index
                        visible: menu.hidden("swatch:" + index)
                        swatch: modelData
                        selected: Qt.colorEqual(modelData, menu.canvas.penColor)
                        tooltip: modelData.toString().toUpperCase() + "\n" + menu.canvas.translate("Edit")
                        hasSecondary: true
                        onClicked: {
                            menu.close()
                            if (selected)
                                menu.row.openColorMenu(menu.anchorButton, "edit", index)
                            else
                                menu.canvas.pickSwatch(index)
                        }
                        onSecondaryClicked: {
                            menu.close()
                            menu.row.openColorMenu(menu.anchorButton, "edit", index)
                        }
                    }
                }
                BarButton {
                    visible: group.modelData.kind === "colors" && menu.hidden("add")
                    icon: "ic_menu_plus"
                    tooltip: menu.canvas.translate("Add Color")
                    onClicked: {
                        menu.close()
                        menu.row.openColorMenu(menu.anchorButton, "add")
                    }
                }
            }

            // the thickness presets the row does not show, as the wide row's
            Flow {
                visible: group.modelData.kind === "presets"
                x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
                width: parent.width - 2 * x
                spacing: Tokens.buttonSpacing
                bottomPadding: Tokens.menuGroupPadding
                Repeater {
                    model: group.modelData.kind === "presets" ? (menu.row.pen.presets || []) : []
                    BarButton {
                        required property var modelData
                        required property int index
                        visible: menu.hidden("preset:" + index)
                        lineWidth: menu.row.presetBar(modelData.width)
                        selected: menu.canvas.penWidthSelected === index
                        tooltip: Tooltips.penWidth(menu.canvas, modelData.width, !!menu.row.pen.relative)
                            + "\n" + menu.canvas.translate("Edit")
                        onClicked: {
                            if (selected) {
                                menu.close()
                                menu.row.openWidthMenu(menu.anchorButton, "stroke", index)
                            } else
                                menu.canvas.penWidthSelected = index
                        }
                    }
                }
            }

            // the eraser's sizes, as the wide row's
            Flow {
                visible: group.modelData.kind === "eraserSizes"
                x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
                width: parent.width - 2 * x
                spacing: Tokens.buttonSpacing
                bottomPadding: Tokens.menuGroupPadding
                Repeater {
                    model: group.modelData.kind === "eraserSizes" ? menu.row.eraserRadii : []
                    BarButton {
                        required property real modelData
                        required property int index
                        lineWidth: Tokens.penPreviewLine(modelData, menu.row.eraserRadii)
                        selected: menu.row.eraserWidthIndex === index
                        tooltip: menu.canvas.translate("Eraser size: %1").replace("%1", Math.round(2 * modelData))
                        onClicked: menu.canvas.setEraserWidth(index)
                    }
                }
            }

            // a submode (an action: one of them is on) as a choice, a toggle as a checkbox, an extra as an item
            Repeater {
                model: group.modelData.entries
                MenuCheckRow {
                    id: optionRow
                    required property var modelData
                    required property int index
                    readonly property bool isToggle: (modelData.name || "").startsWith("toggle:")
                        || modelData.extra === "center" || modelData.extra === "drawLines" || modelData.extra === "tapeSolid"
                    width: parent.width
                    text: menu.canvas.translate(modelData.title)
                    icon: modelData.icon
                    checkable: isToggle
                    checked: modelData.extra === "center" ? !!menu.row.pen.centerOnLine
                        : modelData.extra === "drawLines" ? !!menu.row.pen.drawLines
                        : modelData.extra === "tapeSolid" ? menu.row.tapeSolid : command.checked
                    selected: !isToggle && !modelData.extra && command.checked
                    enabled: modelData.extra ? true : command.enabled
                    menuTop: group.first && index === 0 && group.label === ""
                    menuBottom: group.last && index === group.modelData.entries.length - 1
                    onClicked: {
                        if (modelData.extra)
                            menu.runExtra(modelData.extra)
                        else {
                            command.trigger()
                            // a choice is made: back to the page; a toggle keeps the menu for the next one
                            if (!isToggle)
                                menu.close()
                        }
                    }
                    CoreAction { id: command; canvas: menu.canvas; name: optionRow.modelData.name || "" }
                }
            }
        }
    }
}

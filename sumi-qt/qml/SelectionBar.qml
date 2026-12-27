import QtQuick
import Sumi

// The selection popup (ugui's selToolbar, mainwindow.cpp): a floating toolbar where the core asks for one
//  (SumiCanvas.selectionPopupPos, by the selection's bottom right corner), kept inside the canvas.  Shown
//  whenever a selection exists and is not being dragged, scaled or rotated (qthost.cpp selectionPopup); it
//  follows the selection through pans and zooms.  Two
//  connected toolbars as in the ugui popup's two groups: the clipboard (Cut, Copy, Duplicate, Delete) and
//  the tools (Resize Handwriting and its Skip Lines, Create Link, Screenshot, Edit Image, Save Image), then the
//  selection's style: its colour and width, each opening a row stacked under the bar (the swatches; the
//  thickness presets and solid/dashed/dotted; each row ends in ugui's palette / typed width as a menu), Move
//  to Layer, a menu of the layers, and More (Select All, Select Similar, Invert, Ungroup).  A tap on empty
//  space asks for Paste alone.  As ugui's refreshSelPopup: an empty selection gesture offers only
//  Screenshot, and colour/width only show while the pen toolbar is on the selection (canvas.selection).
Item {
    id: selectionBar

    required property SumiCanvas canvas
    // the space it stays inside, and whether the active pane is in this window (a document window has
    //  its own popup: docs/agent/qt-spike.md "Multiple windows")
    property Item bounds: canvas
    property bool paneHere: true

    visible: canvas.selectionPopupOpen && paneHere
    // below and right of the anchor corner, flipped above and left when it would leave the canvas
    readonly property point anchor: canvas.selectionPopupPos
    x: Math.max(Tokens.toolbarMargin, Math.min(bounds.width - width - Tokens.toolbarMargin,
        anchor.x + Tokens.selectionBarOffset))
    y: anchor.y + Tokens.selectionBarOffset + height > bounds.height - Tokens.toolbarMargin
        ? Math.max(Tokens.toolbarMargin, anchor.y - Tokens.selectionBarOffset - height)
        : anchor.y + Tokens.selectionBarOffset

    // a button running a command and closing the popup, as a click on a ugui popup's button closes it
    component CommandButton: BarButton {
        id: commandButton
        property SumiCanvas canvas
        property alias name: command.name
        property bool keepOpen: false
        // ugui's setupTooltip words where the popup's button has its own; else the action's tooltip or title
        property string tip: ""
        tooltip: tip !== "" ? canvas.translate(tip) : command.tooltip
        shortcut: command.shortcut
        selected: command.checked
        enabled: command.enabled
        onClicked: {
            command.trigger()
            if (!keepOpen)
                commandButton.canvas.closeSelectionPopup()
        }
        CoreAction { id: command; canvas: commandButton.canvas }
    }

    readonly property var selection: canvas.selection
    readonly property bool pasteOnly: canvas.selectionPopupPasteOnly
    readonly property bool hasInk: !pasteOnly && !!selection.hasInk
    // which row is open under the bar: "", "color" or "width"; closed with the popup
    property string expanded: ""
    onVisibleChanged: if (!visible) expanded = ""
    function toggleRow(name) { expanded = expanded === name ? "" : name }

    implicitWidth: column.width
    implicitHeight: column.height

    Column {
        id: column
        spacing: Tokens.segmentGap

    Row {
        id: row
        spacing: Tokens.segmentGap

        // alone after a tap on empty space; beside Screenshot on an area marked with nothing in it
        ToolbarSegment {
            id: pasteSegment
            visible: selectionBar.pasteOnly || !!selectionBar.selection.pasteIntoArea
            joinRight: tools.visible
            CommandButton { canvas: selectionBar.canvas; name: "actionTapPaste"; icon: "ic_menu_paste" }
        }

        ToolbarSegment {
            id: clipboard
            visible: selectionBar.hasInk
            joinRight: true
            joinBottom: optionsRow.visible
            Repeater {
                model: [
                    { action: "actionCut", icon: "ic_menu_cut" },
                    { action: "actionCopy", icon: "ic_menu_copy" },
                    { action: "actionDupSel", icon: "ic_menu_duplicate" },
                    { action: "actionDelete_Selection", icon: "ic_menu_discard" }
                ]
                CommandButton {
                    required property var modelData
                    canvas: selectionBar.canvas
                    name: modelData.action
                    icon: modelData.icon
                }
            }
        }

        ToolbarSegment {
            id: tools
            visible: !selectionBar.pasteOnly
            joinLeft: clipboard.visible || pasteSegment.visible
            joinRight: style.visible
            joinBottom: optionsRow.visible
            // a toggle on the selection: the popup stays to show it
            // its action's checked flag is only set when ugui refreshes its own popup (refreshSelPopup), so
            //  the state comes from the selection
            CommandButton {
                canvas: selectionBar.canvas; name: "actionSmart_Scale"; icon: "ic_menu_smart_scale"; keepOpen: true
                tip: "Drag the round handle to resize the handwriting on its lines"
                visible: selectionBar.hasInk
                selected: !!selectionBar.selection.smartScaleOn
            }
            // Resize Handwriting by text lines: the Insert Space tool's own toggle (insSpaceSkipLines)
            CommandButton {
                canvas: selectionBar.canvas; name: "toggle:insSpaceSkipLines"; icon: "ic_menu_toggle_skip_lines"
                tip: "Text is written on every second line: resize and reflow by text lines"
                keepOpen: true
                visible: selectionBar.hasInk && !!selectionBar.selection.smartScaleOn
            }
            CommandButton {
                canvas: selectionBar.canvas; name: "actionCreate_Link"; icon: "ic_menu_link"
                visible: selectionBar.hasInk
            }
            CommandButton { canvas: selectionBar.canvas; name: "actionScreenshot"; icon: "ic_menu_screenshot" }
            CommandButton {
                canvas: selectionBar.canvas; name: "actionEditImage"; icon: "ic_menu_image"
                visible: !selectionBar.pasteOnly && !!selectionBar.selection.image
            }
            // the image as shown, to a file: the save dialog on desktop, the share sheet on iOS
            //  (ScribbleArea::saveSelectedImage, docs/agent/screenshot.md)
            CommandButton {
                canvas: selectionBar.canvas; name: "actionSaveImage"; icon: "ic_menu_download"
                visible: !selectionBar.pasteOnly && !!selectionBar.selection.image
            }
        }

        ToolbarSegment {
            id: style
            visible: selectionBar.hasInk
            joinLeft: true
            joinBottom: optionsRow.visible
            BarButton {
                visible: !!selectionBar.selection.inkStyle
                swatch: selectionBar.selection.color || "transparent"
                tooltip: selectionBar.canvas.translate("Color")
                selected: selectionBar.expanded === "color"
                onClicked: selectionBar.toggleRow("color")
            }
            BarButton {
                visible: !!selectionBar.selection.inkStyle
                readonly property int preset: selectionBar.canvas.penWidthSelected
                lineWidth: Tokens.presetLineWidths[preset < 0 ? 1 : Math.min(preset, Tokens.presetLineWidths.length - 1)]
                dashStyle: selectionBar.selection.dashStyle || 0
                tooltip: selectionBar.canvas.translate("Width")
                selected: selectionBar.expanded === "width"
                onClicked: selectionBar.toggleRow("width")
            }
            BarButton {
                id: layerButton
                icon: "ic_menu_pagesel"
                tooltip: selectionBar.canvas.translate("Move the selection to another layer")
                enabled: selectionBar.selection.layerCount > 1
                selected: layerMenu.visible
                onClicked: layerMenu.openFor(layerButton)
            }
            // the rest of ugui's Selection menu (selMenu2: Ungroup, Invert, Select All) and Select Similar
            BarButton {
                id: moreButton
                icon: "ic_menu_overflow"
                tooltip: selectionBar.canvas.translate("Selection")
                selected: moreMenu.visible
                onClicked: moreMenu.openBelow(moreButton, true)   // the bar ends at its right edge, often near the window's
            }
        }
    }

    // the colour or the width, under the bar and as wide as it
    ToolbarSegment {
        id: optionsRow
        visible: selectionBar.expanded !== "" && selectionBar.hasInk
        joinTop: true
        minimumWidth: row.width

        Repeater {
            model: selectionBar.expanded === "color" ? selectionBar.canvas.swatches : []
            BarButton {
                required property color modelData
                swatch: modelData
                tooltip: modelData.toString().toUpperCase()
                selected: Qt.colorEqual(modelData, selectionBar.selection.color)
                onClicked: selectionBar.canvas.setSelectionColor(modelData)
            }
        }
        // the rest of ugui's selection colour popup (createSingleSwatch): the theme's palette and a custom colour
        BarButton {
            id: moreColorsButton
            visible: selectionBar.expanded === "color"
            icon: "ic_menu_add_color"
            tooltip: qsTr("Palette and custom colour")
            selected: colorMenu.visible
            onClicked: colorMenu.openFor(optionsRow, moreColorsButton, "selection")
        }

        Repeater {
            model: selectionBar.expanded === "width" ? selectionBar.canvas.penWidthCount : 0
            BarButton {
                required property int index
                lineWidth: Tokens.presetLineWidths[Math.min(index, Tokens.presetLineWidths.length - 1)]
                // the selection's presets are absolute (PenToolbar::presetWidth)
                tooltip: selectionBar.canvas.pen.presets && selectionBar.canvas.pen.presets[index]
                    ? Tooltips.penWidth(selectionBar.canvas, selectionBar.canvas.pen.presets[index].width, false) : ""
                selected: selectionBar.canvas.penWidthSelected === index
                onClicked: selectionBar.canvas.penWidthSelected = index
            }
        }
        Item {
            visible: selectionBar.expanded === "width"
            implicitWidth: 1 + 2 * Tokens.buttonSpacing
            implicitHeight: Tokens.buttonSize
            Rectangle {
                anchors.centerIn: parent
                width: 1
                height: Tokens.dividerHeight
                color: Tokens.toolbarDivider
            }
        }
        Repeater {
            model: selectionBar.expanded === "width" ? 3 : 0   // solid, dashed, dotted
            BarButton {
                required property int index
                lineWidth: Tokens.lineStyleWidth
                dashStyle: index
                tooltip: selectionBar.canvas.translate(["Solid", "Dashed", "Dotted"][index])
                selected: selectionBar.selection.dashStyle === index
                onClicked: selectionBar.canvas.setSelectionDashStyle(index)
            }
        }
        // ugui's selection width popup (createSingleWidth): the width typed or stepped
        BarButton {
            id: typedWidthButton
            visible: selectionBar.expanded === "width"
            icon: "ic_menu_editbox"
            tooltip: qsTr("Type a width")
            selected: widthMenu.visible
            onClicked: widthMenu.openFor(optionsRow, typedWidthButton, "selection", -1)
        }
    }
    }

    // a menu entry runs its core action; the popup is the core's to move or close (a new selection moves it)
    MenuPopup {
        id: moreMenu
        canvas: selectionBar.canvas
        groups: [
            [ { action: "actionSelect_All", icon: "ic_menu_select_all" },
              { action: "actionSelect_Similar" },
              { action: "actionInvert_Selection" },
              { action: "actionUngroup" } ]
        ]
    }

    ColorMenu { id: colorMenu; canvas: selectionBar.canvas }
    PenWidthMenu { id: widthMenu; canvas: selectionBar.canvas }

    // Move to Layer: top layer first, as the sidebar; the layer already holding the whole selection is the
    //  selected item, with a check (picking it only closes the menu), a locked one shows its lock (moving there is allowed: it is how a locked layer is filled)
    MenuPopup {
        id: layerMenu
        canvas: selectionBar.canvas
        property var layers: []
        function openFor(button) {
            layers = selectionBar.canvas.layerList()
            const currentLayerId = selectionBar.selection.layerId
            groups = [layers.map(layer => ({
                text: layer.name !== "" ? layer.name : qsTr("Layer"),
                icon: layer.id === currentLayerId ? "check" : layer.locked ? "ic_menu_lock" : "",
                checked: layer.id === currentLayerId,
                onTriggered: () => {
                    if (layer.id === currentLayerId)
                        return
                    selectionBar.canvas.moveSelectionToLayer(layer.id)
                    selectionBar.canvas.closeSelectionPopup()
                }
            }))]
            openBelow(button, false)
        }
    }
}

import QtQuick
import Sumi

// The selection popup (ugui's selToolbar, mainwindow.cpp): a floating toolbar where the core asks for one
//  (SumiCanvas.selectionPopupPos, the selection's bottom right corner), kept inside the canvas.  Two
//  connected toolbars as in the ugui popup's two groups: the clipboard (Cut, Copy, Duplicate, Delete) and
//  the tools (Resize Handwriting, Create Link, Screenshot).  A tap on empty space asks for Paste alone.
// Not yet here from the ugui popup: the selection's colour, width and layer, Edit Image, and Skip Lines.
Item {
    id: selectionBar

    required property SumiCanvas canvas

    visible: canvas.selectionPopupOpen
    implicitWidth: row.width
    implicitHeight: row.height
    // below and right of the anchor corner, flipped above and left when it would leave the canvas
    readonly property point anchor: canvas.selectionPopupPos
    x: Math.max(Tokens.toolbarMargin, Math.min(canvas.width - width - Tokens.toolbarMargin,
        anchor.x + Tokens.selectionBarOffset))
    y: anchor.y + Tokens.selectionBarOffset + height > canvas.height - Tokens.toolbarMargin
        ? Math.max(Tokens.toolbarMargin, anchor.y - Tokens.selectionBarOffset - height)
        : anchor.y + Tokens.selectionBarOffset

    // a button running a command and closing the popup, as a click on a ugui popup's button closes it
    component CommandButton: BarButton {
        id: commandButton
        property SumiCanvas canvas
        property alias name: command.name
        property bool keepOpen: false
        selected: command.checked
        enabled: command.enabled
        onClicked: {
            command.trigger()
            if (!keepOpen)
                commandButton.canvas.closeSelectionPopup()
        }
        CoreAction { id: command; canvas: commandButton.canvas }
    }

    Row {
        id: row
        spacing: Tokens.segmentGap

        ToolbarSegment {
            visible: selectionBar.canvas.selectionPopupPasteOnly
            CommandButton { canvas: selectionBar.canvas; name: "actionTapPaste"; icon: "ic_menu_paste" }
        }

        ToolbarSegment {
            id: clipboard
            visible: !selectionBar.canvas.selectionPopupPasteOnly
            joinRight: true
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
            visible: clipboard.visible
            joinLeft: true
            // a toggle on the selection: the popup stays to show it
            CommandButton { canvas: selectionBar.canvas; name: "actionSmart_Scale"; icon: "ic_menu_smart_scale"; keepOpen: true }
            CommandButton { canvas: selectionBar.canvas; name: "actionCreate_Link"; icon: "ic_menu_link" }
            CommandButton { canvas: selectionBar.canvas; name: "actionScreenshot"; icon: "ic_menu_screenshot" }
        }
    }
}

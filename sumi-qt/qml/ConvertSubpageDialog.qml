import QtQuick
import QtQuick.Templates as T
import Sumi

// Convert to Subpage's layout chooser (the overflow menu; the ugui AddPageMenu::chooseLayout dialog,
//  docs/agent/ruling-regions.md): the Add Page chooser - the recent row, "More" for the full grid - in a
//  dialog of its own.  A tap converts the current page with that layout (SumiCanvas.convertToSubpage: the
//  layout remembered for the recent row, then ScribbleDoc::convertToSubpage, one undo step) and closes;
//  Cancel does nothing.  Opened by the core's request (DIALOG_CONVERT_SUBPAGE, HostDialogs).
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    function ask() {
        // the chooser reads its entries afresh (recents, custom layouts, the 1:1 halves at today's zoom)
        if (chooserLoader.item)
            chooserLoader.item.reload()
        open()
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    padding: Tokens.dialogPadding
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible
        onActivated: dialog.close()
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: Column {
        spacing: Tokens.dialogPadding

        Text {
            text: qsTr("Convert to Subpage")
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
        }

        Loader {
            id: chooserLoader
            sourceComponent: PaperChooser {
                canvas: dialog.canvas
                colors: "doc"
                recentFirst: true
                // the grid scrolls inside what the window leaves beside the title and the buttons
                maxWidth: (dialog.parent ? dialog.parent.width : 600) - 2 * Tokens.dialogWindowMargin - 2 * Tokens.dialogPadding
                maxHeight: (dialog.parent ? dialog.parent.height : 600) - 2 * Tokens.dialogWindowMargin
                    - 2 * Tokens.dialogPadding - 2 * Tokens.dialogTitleSize - 3 * Tokens.dialogPadding - Tokens.buttonSize
                onPicked: layout => {
                    dialog.close()
                    dialog.canvas.convertToSubpage(layout)
                }
                Component.onCompleted: reload()
            }
        }

        Row {
            anchors.right: parent.right
            DialogButton { text: qsTr("Cancel"); onClicked: dialog.close() }
        }
    }
}

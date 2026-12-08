import QtQuick
import QtQuick.Templates as T
import Sumi

// The core's busy box (ScribbleApp's ProgressBox: Import PDF, Insert PDF, Noteful import) as an M3 dialog
//  without buttons: the title and the core's message ("Importing a.pdf (page 3 of 12)...").  The work runs
//  on the UI thread inside a core call; SumiCanvas::reportProgress lets Qt draw a frame between pages, so
//  this popup has no transitions - an animation would be caught at a frame every 100 ms.  Nothing closes it
//  but the core (canvas.progressShown going false).
T.Popup {
    id: dialog

    property var canvas
    readonly property bool shown: canvas ? canvas.progressShown : false

    onShownChanged: shown ? open() : close()

    // above the home screen and every menu: an import can start from either
    z: 1000
    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    closePolicy: T.Popup.NoAutoClose
    padding: Tokens.dialogPadding
    width: Math.min(parent ? parent.width - 2 * Tokens.dialogWindowMargin : Tokens.dialogWidth,
        Tokens.progressDialogWidth)
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    enter: null
    exit: null

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: Column {
        spacing: Tokens.dialogPadding / 2

        Text {
            width: parent.width
            text: dialog.canvas ? dialog.canvas.progressTitle : ""
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
            wrapMode: Text.Wrap
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: dialog.canvas ? dialog.canvas.progressMessage : ""
            color: Tokens.dialogText
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyMediumSize
            wrapMode: Text.Wrap
        }
    }
}

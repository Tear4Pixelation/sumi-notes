import QtQuick
import QtQuick.Templates as T
import Sumi

// A wait the core ends itself (SumiCanvas::waitForCore: ScribbleSync's "Connecting to whiteboard ... please
//  wait." and "Reconnecting"), the ugui one-button message box that the server's data closes.  The core keeps
//  running its events meanwhile; the box goes when the core says so (waitEnded) or its button cancels.
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    property int waitId: 0
    property string title: ""
    property string message: ""
    property string cancelLabel: ""

    Connections {
        target: dialog.canvas
        function onWaitRequested(id, title, message, cancelLabel) {
            dialog.waitId = id
            dialog.title = title
            dialog.message = message
            dialog.cancelLabel = cancelLabel
            dialog.open()
        }
        function onWaitEnded(id) {
            if (id === dialog.waitId) {
                dialog.waitId = 0
                dialog.close()
            }
        }
    }
    function cancel() {
        if (waitId)
            canvas.cancelWait(waitId)
    }

    // above the dialog that started it (the whiteboard form stays up under it)
    z: 1000
    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.NoAutoClose
    padding: Tokens.dialogPadding
    width: Math.min(parent ? parent.width - 2 * Tokens.dialogWindowMargin : Tokens.dialogWidth,
        Tokens.progressDialogWidth)
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible
        onActivated: dialog.cancel()
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: Column {
        spacing: Tokens.dialogPadding

        Text {
            width: parent.width
            text: dialog.title
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
            wrapMode: Text.Wrap
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: dialog.message
            color: Tokens.dialogText
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyMediumSize
            wrapMode: Text.Wrap
        }
        DialogButton {
            anchors.right: parent.right
            text: dialog.cancelLabel || qsTr("Cancel")
            onClicked: dialog.cancel()
        }
    }
}

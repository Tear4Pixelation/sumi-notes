import QtQuick
import QtQuick.Templates as T
import Sumi

// The core's message boxes (ScribbleApp::messageBox: "Save changes?", a save conflict, an error) as an M3
//  basic dialog: title, supporting text, the core's buttons as text buttons.  SumiCanvas.messageBoxRequested
//  feeds show(); boxes asked while one is up wait in a queue and come in the order they were asked.
//  The core lists its buttons default first (Enter) and cancel last; M3 puts the confirming action at the
//  end, so the row is drawn in reverse.  A row too wide for the dialog stacks, the default on top.
//  Escape dismisses (answer -1: the core's "" - Cancel, Keep Both, Skip); a tap beside the dialog
//  dismisses only a box with one button, so a stray tap never answers a question.
T.Popup {
    id: dialog

    // id 0: the core does not wait for this one (one button)
    signal answered(int id, int buttonIndex)

    property var queue: []
    property int boxId: 0
    property int boxType: 0
    property string title: ""
    property string message: ""
    property var buttons: []
    property bool answeredCurrent: false

    function show(id, type, titleText, messageText, buttonLabels) {
        queue.push({ id: id, type: type, title: titleText, message: messageText, buttons: buttonLabels })
        if (!visible)
            showNext()
    }
    function showNext() {
        if (queue.length === 0)
            return
        const box = queue.shift()
        boxId = box.id
        boxType = box.type
        title = box.title
        message = box.message
        buttons = box.buttons
        answeredCurrent = false
        messageView.contentY = 0
        open()
    }
    function answer(buttonIndex) {
        if (answeredCurrent)
            return
        answeredCurrent = true
        answered(boxId, buttonIndex)
        close()
    }

    // above every other popup: a box can come from a command run inside a menu or dialog
    z: 1000
    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: buttons.length > 1 ? T.Popup.CloseOnEscape : (T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside)
    padding: Tokens.dialogPadding

    readonly property real roomWidth: parent ? parent.width - 2 * Tokens.dialogWindowMargin : Tokens.dialogWidth
    readonly property real roomHeight: parent ? parent.height - 2 * Tokens.dialogWindowMargin : 0
    // as wide as the button row wants, within M3's range and the window
    readonly property real rowWidth: buttonRow.implicitWidth + leftPadding + rightPadding
    width: Math.min(roomWidth, Math.max(Tokens.dialogWidth, Math.min(Tokens.messageDialogMaxWidth, rowWidth)))
    readonly property bool stacked: rowWidth > width
    implicitHeight: Math.min(roomHeight, contentItem.implicitHeight + topPadding + bottomPadding)

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    // dismissed without a button: the core's safe answer
    onClosed: {
        if (!answeredCurrent) {
            answeredCurrent = true
            answered(boxId, -1)
        }
        Qt.callLater(showNext)
    }

    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible
        onActivated: dialog.close()
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dialog.visible && dialog.buttons.length > 0
        onActivated: dialog.answer(0)
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: Column {
        spacing: Tokens.dialogPadding

        Text {
            id: titleText
            width: parent.width
            text: dialog.title
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
            wrapMode: Text.Wrap
        }
        // the supporting text, scrolled when the window cannot fit it (the About box, a long error)
        Flickable {
            id: messageView
            width: parent.width
            visible: dialog.message !== ""
            readonly property real heightLeft: dialog.roomHeight - dialog.topPadding - dialog.bottomPadding
                - titleText.height - actions.height - 2 * Tokens.dialogPadding
            height: Math.max(0, Math.min(messageText.implicitHeight, heightLeft))
            implicitHeight: messageText.implicitHeight
            contentHeight: messageText.implicitHeight
            clip: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            Text {
                id: messageText
                width: messageView.width
                text: dialog.message
                color: Tokens.dialogText
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.bodyMediumSize
                wrapMode: Text.Wrap
            }
        }
        Item {
            id: actions
            width: parent.width
            height: dialog.stacked ? buttonColumn.implicitHeight : buttonRow.implicitHeight

            // side by side, the core's default at the right end.  Hidden by opacity, not visible: an
            //  invisible Row lays out nothing, and its width is what decides whether to stack
            Row {
                id: buttonRow
                opacity: dialog.stacked ? 0 : 1
                enabled: !dialog.stacked
                anchors.right: parent.right
                spacing: Tokens.buttonSpacing
                layoutDirection: Qt.RightToLeft
                Repeater {
                    model: dialog.buttons
                    DialogButton {
                        required property string modelData
                        required property int index
                        text: modelData
                        onClicked: dialog.answer(index)
                    }
                }
            }
            // stacked, right aligned, the default on top
            Column {
                id: buttonColumn
                visible: dialog.stacked
                anchors.right: parent.right
                spacing: Tokens.buttonSpacing
                Repeater {
                    model: dialog.stacked ? dialog.buttons : []
                    DialogButton {
                        required property string modelData
                        required property int index
                        anchors.right: parent.right
                        text: modelData
                        onClicked: dialog.answer(index)
                    }
                }
            }
        }
    }
}

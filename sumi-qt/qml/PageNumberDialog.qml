import QtQuick
import QtQuick.Templates as T
import Sumi

// Which page of a document of several to insert: the ugui TagNameDialog "Insert page (1-N)" that Insert PDF
//  (one page as an image) and Insert Document (one page's ink) ask.  The core waits for the answer
//  (SumiCanvas::askPageNumber, a nested loop like a message box): Insert answers the page, 1-based, Cancel,
//  Escape or a tap beside the dialog answers 0 and nothing is inserted.  The page is a stepper as in the
//  link dialog, clamped to 1..pageCount, the first page suggested.
T.Popup {
    id: dialog

    property var canvas
    property int requestId: 0
    property string title: ""
    property string prompt: ""
    property int pageCount: 1
    property int page: 1
    property bool answeredCurrent: false

    function setPage(value) {
        page = Math.max(1, Math.min(pageCount, value))
    }
    function answer(pageNumber) {
        if (answeredCurrent)
            return
        answeredCurrent = true
        if (canvas)
            canvas.answerPageNumber(requestId, pageNumber)
        close()
    }

    Connections {
        target: dialog.canvas
        function onPageNumberRequested(id, titleText, promptText, count) {
            dialog.requestId = id
            dialog.title = titleText
            dialog.prompt = promptText
            dialog.pageCount = Math.max(1, count)
            dialog.page = 1
            dialog.answeredCurrent = false
            dialog.open()
        }
    }

    z: 1000
    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    padding: Tokens.dialogPadding
    width: Math.min(parent ? parent.width - 2 * Tokens.dialogWindowMargin : Tokens.dialogWidth,
        Tokens.progressDialogWidth)
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    onClosed: answer(0)

    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dialog.visible
        onActivated: { dialog.contentItem.forceActiveFocus(); dialog.answer(dialog.page) }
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
            text: dialog.prompt
            color: Tokens.dialogText
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyMediumSize
            wrapMode: Text.Wrap
        }
        // - page + and the count, one row of a connected list
        Item {
            width: parent.width
            height: Tokens.formRowHeight
            Rectangle {
                anchors.fill: parent
                color: Tokens.formRow
                radius: Tokens.settingsListOuterCorner
            }
            Item {
                anchors.left: parent.left
                anchors.right: pageCountText.left
                height: parent.height
                StepperField {
                    label: qsTr("Page")
                    valueText: String(dialog.page)
                    onStepped: steps => dialog.setPage(dialog.page + steps)
                    onEdited: text => {
                        const value = parseInt(text)
                        if (!isNaN(value))
                            dialog.setPage(value)
                    }
                }
            }
            Text {
                id: pageCountText
                anchors.right: parent.right
                anchors.rightMargin: Tokens.formRowPaddingH
                anchors.verticalCenter: parent.verticalCenter
                width: Tokens.linkPageCountWidth
                text: qsTr("of %1").arg(dialog.pageCount)
                color: Tokens.formSubtle
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
            }
        }
        Row {
            anchors.right: parent.right
            spacing: Tokens.buttonSpacing
            DialogButton {
                text: qsTr("Cancel")
                onClicked: dialog.answer(0)
            }
            DialogButton {
                text: qsTr("Insert")
                onClicked: { dialog.contentItem.forceActiveFocus(); dialog.answer(dialog.page) }
            }
        }
    }
}

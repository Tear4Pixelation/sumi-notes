import QtQuick
import QtQuick.Templates as T
import Sumi

// Whiteboard Info (the Whiteboard menu while a session runs; the ugui SyncInfoDialog): the whiteboard's
//  server/ID, read only and selectable to pass on, and who is connected, read again whenever the user
//  count changes.  Disconnect is the core's question and ends the session (SumiHost::disconnectWhiteboard).
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    property var info: ({})
    function refresh() {
        info = canvas.whiteboardInfo()
        idRow.text = info.id || ""
    }
    function ask() {
        refresh()
        if (info.id === undefined)
            return
        open()
    }
    // a user joining or leaving, or the session ending
    readonly property int sessionState: canvas.whiteboardState
    onSessionStateChanged: {
        if (!visible)
            return
        if (sessionState === 0)
            close()
        else
            refresh()
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    width: Math.min(parent ? parent.width - 2 * Tokens.dialogWindowMargin : Tokens.whiteboardDialogWidth,
        Tokens.whiteboardDialogWidth)
    padding: Tokens.dialogPadding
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
            width: parent.width
            text: qsTr("Whiteboard Info")
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
        }

        TextFieldRow {
            id: idRow
            first: true
            last: true
            label: qsTr("ID")
            readOnly: true
        }

        Column {
            width: parent.width
            spacing: Tokens.formCaptionGap

            Text {
                leftPadding: Tokens.formRowPaddingH
                text: qsTr("Users")
                color: Tokens.formSubtle
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelMediumSize
            }
            // the users as joined rows; a long list scrolls
            Flickable {
                id: userList
                width: parent.width
                readonly property var users: dialog.info.users || []
                height: Math.min(users.length, Tokens.whiteboardUserRowsMax) * (Tokens.formRowHeight + Tokens.settingsListGap)
                    - (users.length > 0 ? Tokens.settingsListGap : 0)
                contentHeight: userColumn.height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: userColumn
                    width: userList.width
                    spacing: Tokens.settingsListGap
                    Repeater {
                        model: userList.users
                        FormRow {
                            required property string modelData
                            required property int index
                            first: index === 0
                            last: index === userList.users.length - 1
                            label: modelData
                        }
                    }
                }
            }
            Text {
                visible: (dialog.info.users || []).length === 0
                leftPadding: Tokens.formRowPaddingH
                text: qsTr("Waiting for others to join")
                color: Tokens.formSubtle
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.bodyMediumSize
            }
        }

        Item {
            width: parent.width
            height: Tokens.textButtonHeight
            DialogButton {
                anchors.left: parent.left
                text: qsTr("Disconnect")
                tint: Tokens.menuDanger
                onClicked: {
                    if (dialog.canvas.disconnectWhiteboard())
                        dialog.close()
                }
            }
            DialogButton {
                anchors.right: parent.right
                text: qsTr("OK")
                onClicked: dialog.close()
            }
        }
    }
}

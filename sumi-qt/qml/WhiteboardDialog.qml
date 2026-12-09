import QtQuick
import QtQuick.Templates as T
import Sumi

// Create Whiteboard (editor overflow menu) and Join Whiteboard (home screen FAB menu): the ugui
//  SyncCreateDialog, SyncOpenDialog and SyncLoginDialog (syncdialog.cpp) as one dialog with three stages.
//  The core opens it (ScribbleApp::shareDocument / openSharedDoc ask for dialogKind 4 / 5 after their
//  disconnect question and save); every button goes back to the core, which does the network calls as its
//  ugui loops do (docs/agent/qt-spike.md "Whiteboard dialogs"):
//  - the form: Title, ID (a random one suggested) and Lecture mode to create; the ID to join.  Server is the
//    ugui ID field's "server/id" prefix as its own row, starting at the configured server; an ID with its
//    own server or login ("user:pass@server/id") is sent as typed.
//  - the login, when the server wants one: User, Password, Save password (only for the configured server).
//  A failure keeps the dialog with the core's message ("Error creating whiteboard", "Incorrect username or
//  password.").  Joining replaces the active document; `joined` tells the home screen to step aside.
T.Popup {
    id: dialog

    required property SumiCanvas canvas
    signal joined()

    property bool create: true
    property string stage: "form"     // "form" | "login"
    property string message: ""
    property bool messageIsError: false
    property bool canSavePassword: false
    property bool savePassword: false

    function ask(createMode) {
        const defaults = canvas.whiteboardDefaults()
        if (defaults.id === undefined)
            return
        create = createMode
        stage = "form"
        message = ""
        titleRow.text = defaults.title
        idRow.text = createMode ? defaults.id : ""
        serverRow.text = defaults.server
        lectureMode = false
        passwordRow.text = ""
        open()
        Qt.callLater(idRow.focusField)
    }
    property bool lectureMode: false

    // the ugui ID field's syntax: [user[:pass]@][server/]id[?query]
    function address() {
        const id = idRow.text.trim()
        const server = serverRow.text.trim()
        if (server === "" || id.indexOf("/") >= 0 || id.indexOf("@") >= 0 || id.startsWith("swb://"))
            return id
        return server + "/" + id
    }
    readonly property bool canAccept: stage === "form" ? idRow.text.trim() !== "" : userRow.text.trim() !== ""

    function accept() {
        if (!canAccept)
            return
        contentItem.forceActiveFocus()
        const reply = stage === "form"
            ? canvas.whiteboardSubmit(create, address(), titleRow.text, lectureMode)
            : canvas.whiteboardLogin(userRow.text, passwordRow.text, savePassword)
        handle(reply)
    }
    function handle(reply) {
        if (reply.result === 0) {
            close()
            if (!create)
                dialog.joined()
            return
        }
        message = reply.message
        if (reply.result === 2) {
            // a first login asks politely ("Login to host"); a second one says what was wrong
            messageIsError = stage === "login"
            if (stage !== "login") {
                const form = canvas.whiteboardLoginForm()
                userRow.text = form.user || ""
                canSavePassword = !!form.canSavePassword
                savePassword = !!form.savePasswordDefault
            }
            stage = "login"
            passwordRow.text = ""
            Qt.callLater(() => userRow.text === "" ? userRow.focusField() : passwordRow.focusField())
        } else {
            messageIsError = true
            stage = "form"
            Qt.callLater(idRow.focusField)
        }
    }
    function cancel() {
        canvas.whiteboardCancel()
        close()
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.NoAutoClose
    width: Math.min(parent ? parent.width - 2 * Tokens.dialogWindowMargin : Tokens.whiteboardDialogWidth,
        Tokens.whiteboardDialogWidth)
    padding: Tokens.dialogPadding
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding

    T.Overlay.modal: Rectangle {
        color: Tokens.scrim
        // a tap beside the dialog cancels, as Escape does
        MouseArea { anchors.fill: parent; onClicked: dialog.cancel() }
    }

    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible
        onActivated: dialog.cancel()
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dialog.visible
        onActivated: dialog.accept()
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: Column {
        spacing: Tokens.dialogPadding

        Text {
            width: parent.width
            text: dialog.stage === "login" ? qsTr("Whiteboard Login")
                : dialog.create ? qsTr("Create Whiteboard") : qsTr("Join Whiteboard")
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
            wrapMode: Text.Wrap
        }

        Text {
            width: parent.width
            visible: dialog.message !== ""
            text: dialog.message
            color: dialog.messageIsError ? Tokens.formWarning : Tokens.dialogText
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyMediumSize
            wrapMode: Text.Wrap
        }

        // the form: one connected list of fields, then lecture mode as its own surface
        Column {
            width: parent.width
            visible: dialog.stage === "form"
            spacing: Tokens.formSectionGap

            Column {
                width: parent.width
                spacing: Tokens.settingsListGap
                TextFieldRow {
                    id: titleRow
                    visible: dialog.create
                    first: true
                    label: qsTr("Title")
                    onAccepted: dialog.accept()
                }
                TextFieldRow {
                    id: idRow
                    first: !dialog.create
                    label: qsTr("ID")
                    placeholder: dialog.create ? "" : qsTr("Whiteboard ID")
                    onAccepted: dialog.accept()
                }
                TextFieldRow {
                    id: serverRow
                    last: true
                    label: qsTr("Server")
                    placeholder: "www.styluslabs.com"
                    inputHints: Qt.ImhUrlCharactersOnly
                    onAccepted: dialog.accept()
                }
            }
            SwitchRow {
                visible: dialog.create
                first: true
                last: true
                label: qsTr("Lecture mode")
                checked: dialog.lectureMode
                onToggled: dialog.lectureMode = !dialog.lectureMode
            }
        }

        // the login
        Column {
            width: parent.width
            visible: dialog.stage === "login"
            spacing: Tokens.settingsListGap
            TextFieldRow {
                id: userRow
                first: true
                label: qsTr("User")
                onAccepted: passwordRow.focusField()
            }
            TextFieldRow {
                id: passwordRow
                last: !dialog.canSavePassword
                label: qsTr("Password")
                echoMode: TextInput.Password
                onAccepted: dialog.accept()
            }
            SwitchRow {
                visible: dialog.canSavePassword
                last: true
                label: qsTr("Save password")
                checked: dialog.savePassword
                onToggled: dialog.savePassword = !dialog.savePassword
            }
        }

        Row {
            anchors.right: parent.right
            spacing: Tokens.buttonSpacing
            DialogButton { text: qsTr("Cancel"); onClicked: dialog.cancel() }
            DialogButton {
                text: dialog.stage === "login" ? qsTr("Log In") : dialog.create ? qsTr("Create") : qsTr("Join")
                enabled: dialog.canAccept
                onClicked: dialog.accept()
            }
        }
    }
}

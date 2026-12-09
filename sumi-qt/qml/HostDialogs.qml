import QtQuick
import Sumi

// The dialogs the core asks for instead of opening ugui's (SumiHost::requestDialog, docs/agent/qt-spike.md
//  "Page Setup, margin and theme dialogs", "Whiteboard dialogs"): Page Setup, Change Margin, Theme, Create /
//  Join Whiteboard, Whiteboard Info and Convert to Subpage's chooser, plus the core's wait for the whiteboard
//  server; and the library (the home screen, Main.qml's).  A request is a new canvas.dialogRevision; it is
//  cleared and the dialog opened after the core call that asked returns.
//  `pageSetup` is also the layout editor (the Add Page chooser's long press, "New layout").
Item {
    id: hostDialogs

    required property SumiCanvas canvas
    property alias pageSetup: pageSetupDialog

    readonly property int requestRevision: canvas.dialogRevision
    onRequestRevisionChanged: Qt.callLater(openRequested)
    function openRequested() {
        const kind = canvas.dialogKind
        if (!kind)
            return
        canvas.clearDialogRequest()
        if (kind === 1)
            pageSetupDialog.openPage()
        else if (kind === 2)
            marginDialog.ask()
        else if (kind === 3)
            themeDialog.ask()
        else if (kind === 4 || kind === 5)
            whiteboardDialog.ask(kind === 4)
        else if (kind === 6)
            whiteboardInfoDialog.ask()
        else if (kind === 7)
            convertSubpageDialog.ask()
        else if (kind === 8)
            libraryRequested()
    }
    // the core asked for its library (Open / Ctrl+O, Discard Changes, closing the last tab): the home screen
    signal libraryRequested()
    // joined a whiteboard: it replaced the active document, so the home screen steps aside
    signal whiteboardOpened()

    WhiteboardDialog {
        id: whiteboardDialog
        canvas: hostDialogs.canvas
        onJoined: hostDialogs.whiteboardOpened()
    }
    WhiteboardInfoDialog {
        id: whiteboardInfoDialog
        canvas: hostDialogs.canvas
    }
    WaitDialog { canvas: hostDialogs.canvas }

    PageSetupDialog {
        id: pageSetupDialog
        canvas: hostDialogs.canvas
    }
    MarginDialog {
        id: marginDialog
        canvas: hostDialogs.canvas
    }
    ThemeDialog {
        id: themeDialog
        canvas: hostDialogs.canvas
    }
    ConvertSubpageDialog {
        id: convertSubpageDialog
        canvas: hostDialogs.canvas
    }
}

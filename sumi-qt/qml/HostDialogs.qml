import QtQuick
import Sumi

// The dialogs the core asks for instead of opening ugui's (SumiHost::requestDialog, docs/agent/qt-spike.md
//  "Page Setup, margin and theme dialogs"): Page Setup, Change Margin and Theme.  A request is a new
//  canvas.dialogRevision; it is cleared and the dialog opened after the core call that asked returns.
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
    }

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
}

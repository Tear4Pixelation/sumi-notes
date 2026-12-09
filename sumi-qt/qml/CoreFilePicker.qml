import QtQuick
import QtQuick.Dialogs
import QtQuick.Templates as T
import Sumi

// The core's file pickers (FilePicker in the core -> SumiHost::askFilePath -> canvas.filePickerRequested): Save
//  As, Export PDF / PNG / Native, Insert Document, Insert Image, the core's imports, Save Screenshot.  Qt's
//  FileDialog, so the platform's (or the portal's) dialog where Qt has one.  The core waits for each answer in
//  a nested event loop, so there is only ever one request.  It opens where the last file was picked (the
//  canvas keeps that, and only ever names a folder that exists).
Item {
    id: picker

    required property SumiCanvas canvas
    property int requestId: 0

    Connections {
        target: picker.canvas
        function onFilePickerRequested(id, save, title, suggestedName, nameFilters, folder) {
            picker.requestId = id
            dialog.title = title
            dialog.fileMode = save ? FileDialog.SaveFile : FileDialog.OpenFile
            dialog.nameFilters = nameFilters
            dialog.currentFolder = folder
            // the platform's and the portal's dialogs show the suggested name; Qt's own fallback dialog leaves its
            //  name field empty for a file that does not exist yet (Qt 6.12)
            dialog.selectedFile = save && suggestedName !== ""
                ? folder.toString() + "/" + encodeURIComponent(suggestedName) : ""
            dialog.open()
            if (save)
                nameHint.show(suggestedName)
        }
    }

    FileNameHint { id: nameHint }

    FileDialog {
        id: dialog
        // Qt's own dialog (no platform or portal one) inside the window like every other dialog, not a window
        //  of its own; a native dialog is unaffected
        popupType: T.Popup.Item
        // a name typed without an extension gets the chosen filter's (the core adds the first one otherwise)
        defaultSuffix: selectedNameFilter.extensions.length > 0 && selectedNameFilter.extensions[0] !== "*"
            ? selectedNameFilter.extensions[0] : ""
        onAccepted: picker.canvas.answerFilePicker(picker.requestId, selectedFile)
        onRejected: picker.canvas.answerFilePicker(picker.requestId, "")
    }
}

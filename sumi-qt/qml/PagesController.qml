import QtQuick
import QtQuick.Dialogs
import QtQuick.Templates as T
import QtCore
import Sumi

// The Pages view's state and actions (docs/agent/page-management.md), kept in the window rather than in a
//  Sidebar: the pinned and the floating sidebar are two instances, and select mode survives pinning,
//  moving to the other side and closing the sidebar.  Leaving the Pages view or switching documents ends it.
//  Pages are 0-based numbers into canvas.pages; the selection is by uid (Page::uid), as in the ugui view.
//  Every edit is the core's own call (SumiCanvas.movePages / deletePages), so undo is one step as there.
Item {
    id: controller

    required property SumiCanvas canvas
    // a result to show in the snackbar
    signal notice(string text)

    property bool active: false
    property var selected: ({})   // uid -> true
    readonly property int count: Object.keys(selected).length

    function enter() { selected = {}; active = true }
    function exit() { active = false; selected = {} }
    function isSelected(uid) { return !!selected[uid] }
    function toggle(uid) {
        const next = Object.assign({}, selected)
        if (next[uid])
            delete next[uid]
        else
            next[uid] = true
        selected = next
    }
    // the selected pages in document order (not the order they were tapped)
    function selectedPageNums() {
        const numbers = []
        canvas.pages.forEach((page, pagenum) => { if (selected[page.uid]) numbers.push(pagenum) })
        return numbers
    }

    // another document: its pages are not the ones selected
    readonly property int documentTab: canvas.activeTab
    onDocumentTabChanged: exit()
    // a page gone (deleted, an undone insert) leaves the selection
    Connections {
        target: controller.canvas
        function onListsChanged() {
            if (controller.count === 0)
                return
            const present = {}
            for (const page of controller.canvas.pages)
                if (controller.selected[page.uid])
                    present[page.uid] = true
            if (Object.keys(present).length !== controller.count)
                controller.selected = present
        }
    }

    // --- moving: in select mode a selected page carries the whole selection, any other only itself
    function carriesSelection(source) {
        const page = canvas.pages[source]
        return active && !!page && isSelected(page.uid)
    }
    function movingPages(source) { return carriesSelection(source) ? selectedPageNums() : [source] }
    // where a drop would go, or false: onto one of the moving pages it is refused (Sidebar::dropPages; the
    //  core refuses it too); front is the leading half of page 1, the one way before it
    function dropAllowed(source, target, front) {
        if (target < 0 || target >= canvas.pages.length)
            return false
        return front || movingPages(source).indexOf(target) < 0
    }
    function drop(source, target, front) {
        if (!dropAllowed(source, target, front))
            return false
        const carrying = carriesSelection(source)
        const moving = movingPages(source)
        const dest = canvas.movePages(moving, front ? -1 : target)
        if (dest < 0)
            return false
        if (carrying) {
            // the moved pages are clones with new uids: the selection follows them by position
            const next = {}
            for (let i = 0; i < moving.length && dest + i < canvas.pages.length; ++i)
                next[canvas.pages[dest + i].uid] = true
            selected = next
        }
        return true
    }

    // a full copy of each page right after it (one undo step); the selection moves to the copies, by position
    function duplicatePages(pageNums) {
        if (pageNums.length === 0)
            return
        const sorted = pageNums.slice().sort((a, b) => a - b)
        const dest = canvas.duplicatePages(sorted)
        if (dest < 0 || !active)
            return
        // the copy of sorted[i] sits at sorted[i] + 1 + i
        const next = {}
        for (let i = 0; i < sorted.length; ++i) {
            const copy = canvas.pages[sorted[i] + 1 + i]
            if (copy)
                next[copy.uid] = true
        }
        selected = next
    }

    function deletePages(pageNums) {
        if (pageNums.length > 0 && canvas.deletePages(pageNums))
            selected = {}
    }

    // --- exports, through a save dialog: kind 0 PDF, 1 a Sumi document (svgz), 2 PNG (one per page)
    readonly property var exportKinds: [
        { title: qsTr("Export PDF"), extension: "pdf", filter: qsTr("PDF files (*.pdf)") },
        { title: qsTr("Export Notebook"), extension: "svgz", filter: qsTr("Sumi documents (*.svgz)") },
        { title: qsTr("Export PNG"), extension: "png", filter: qsTr("PNG images (*.png)") }
    ]
    function exportPages(kind, pageNums) {
        if (pageNums.length === 0)
            return
        exportDialog.kind = kind
        exportDialog.pageNums = pageNums
        const folder = exportDialog.lastFolder.toString() !== "" ? exportDialog.lastFolder
            : StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        exportDialog.currentFolder = folder
        const suggestedName = canvas.pagesExportName(pageNums) + "." + exportKinds[kind].extension
        exportDialog.selectedFile = folder + "/" + encodeURIComponent(suggestedName)
        exportDialog.open()
        nameHint.show(suggestedName)  // Qt's own dialog does not show it for a file that does not exist yet
    }

    FileNameHint { id: nameHint }

    FileDialog {
        id: exportDialog
        popupType: T.Popup.Item   // Qt's own dialog inside the window: a separate one crashed Xwayland on close
        property int kind: 0
        property var pageNums: []
        property url lastFolder: ""
        title: controller.exportKinds[kind].title
        fileMode: FileDialog.SaveFile
        defaultSuffix: controller.exportKinds[kind].extension
        nameFilters: [controller.exportKinds[kind].filter]
        onAccepted: {
            lastFolder = currentFolder
            const fileName = decodeURIComponent(selectedFile.toString().split("/").pop())
            if (controller.canvas.exportPages(kind, pageNums, selectedFile))
                controller.notice(pageNums.length === 1 ? qsTr("Exported 1 page as %1").arg(fileName)
                    : qsTr("Exported %1 pages as %2").arg(pageNums.length).arg(fileName))
            else
                controller.notice(qsTr("Couldn't export. Try a different folder."))
        }
    }
}

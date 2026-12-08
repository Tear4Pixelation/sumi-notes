import QtQuick
import Sumi

// The editor's tag button's menu: the ugui TagMenu (tagmenu.cpp, docs/agent/page-tags.md) as a TagMenu.
//  First "Add tags to": This Page or Whole Notebook, then the tags.
//  - Whole Notebook: each tick sets the open notebook's own tags at once (ScribbleDoc::setDocTags; not undoable).
//  - This Page: nothing happens until Done.  Tags unticked come off the page (one undo step), tags newly
//    ticked ride on the pointer until a press places them, with a to-do box when "Add it as a to-do" is on
//    (it starts off each time).  Closing without Done drops the edit.
TagMenu {
    id: pageMenu

    property bool forPage: false
    property int pagenum: -1
    property var initialIds: []

    choices: [
        { text: qsTr("This Page"), icon: "ic_menu_pagesel" },
        { text: qsTr("Whole Notebook"), icon: "ic_menu_document" }
    ]
    choiceLabel: qsTr("Add tags to")
    todoOffered: forPage
    doneText: forPage ? qsTr("Done") : ""

    onAboutToShow: {
        forPage = false
        todoChecked = false
    }
    onChosen: index => {
        forPage = index === 0
        if (forPage) {
            pagenum = canvas.currentPage - 1
            initialIds = canvas.pageTags(pagenum)
            showTags(qsTr("Tag page %1").arg(pagenum + 1), initialIds)
        } else {
            initialIds = canvas.notebookTags()
            showTags(qsTr("Tag notebook"), initialIds)
        }
    }
    onToggled: (tagId, checked) => {
        if (!forPage)
            canvas.setNotebookTags(checkedIds)
    }
    onDone: {
        const removed = initialIds.filter(id => !checkedIds.includes(id))
        const added = checkedIds.filter(id => !initialIds.includes(id))
        const todo = todoChecked
        close()
        canvas.tagPage(pagenum, removed, added, todo)
    }
}

import QtQuick
import QtQuick.Templates as T
import QtQuick.Dialogs
import Sumi

// The home screen (docs/agent/qt-spike.md "Home screen"): Hiki's main screen (hiki/docs/ui-sidebar.md) with
//  the library in it.  The rail on the window surface is the ugui library's sidebar: All Documents, the
//  pinned tags, then the tag tree (a tag filters to itself and its subtags; docs/agent/pinned-tags.md).
//  The rounded pane holds the documents of the filter as a grid of cards, newest first or by name (Sort),
//  under a header with the filter's name and a search field; a FAB menu adds (New Notebook, the imports, Join Whiteboard).
Rectangle {
    id: home

    required property SumiCanvas canvas
    required property TextDialog textDialog
    required property ConfirmDialog confirmDialog
    signal documentOpened()
    signal settingsClicked()
    signal notice(string text)  // for the snackbar

    color: Tokens.windowFrame

    // the phone layout (docs/agent/qt-spike.md, "Phone layout"): the rail is a modal drawer opened from the
    //  header's menu button, closed by a tap on the scrim, a swipe, or a pick in it; the pane takes the width,
    //  the search field goes under the title
    property bool compact: false
    property real safeInsetTop: 0
    property real safeInsetBottom: 0
    property real safeInsetLeft: 0
    // the FAB and the select bar from the pane's bottom: the safe area counts toward the margin
    readonly property real floatingBottomMargin: Math.max(Tokens.fabMargin, safeInsetBottom)
    readonly property real panePadding: compact ? Tokens.homePanePaddingCompact : Tokens.homePanePadding
    // two columns of cards on a 360 phone, which at the wide sizes got one
    readonly property real cardGap: compact ? Tokens.cardGapCompact : Tokens.cardGap
    readonly property real cardMinWidth: compact ? Tokens.cardMinWidthCompact : Tokens.cardMinWidth
    // a pick in the drawer (a filter, Settings) closes it; in multi-select tags it stays for the next tick
    function railPicked() {
        if (compact)
            railDrawer.close()
    }
    onCompactChanged: if (!compact) railDrawer.close()
    ModalDrawer {
        id: railDrawer
        insetTop: home.safeInsetTop
        insetBottom: home.safeInsetBottom
        insetSide: home.safeInsetLeft
    }

    // takes the presses that miss a control, so none reaches the canvas underneath
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    // --- data ---
    property var library: null
    function reload() {
        library = canvas.library()
        sortOrder = canvas.configInt("docListSort", 1)
        pinnedIds = parseIds(canvas.configValueText("pinnedTags"))
        defaultTagId = String(canvas.configValueText("defaultTag") || "")
        tagUndoLabel = canvas.tagUndoLabel()
    }
    Connections {
        target: home.canvas
        function onLibraryChanged() { home.reload() }
        function onPrefsChanged() { home.reload() }
    }
    onVisibleChanged: {
        if (visible && canvas.ready)
            reload()
        if (!visible)
            addButton.menuOpen = false
    }
    Component.onCompleted: if (canvas.ready) reload()
    Connections {
        target: home.canvas
        function onReadyChanged() {
            if (!home.canvas.ready)
                return
            home.reload()
            // the default tag is the filter a start begins with (TagDocList)
            if (home.defaultTagId !== "" && home.tagIndex[home.defaultTagId] !== undefined)
                home.activeTags = [home.defaultTagId]
        }
    }

    function parseIds(text) {
        return text ? String(text).split(",").filter(id => id !== "") : []
    }
    property var pinnedIds: []
    property string defaultTagId: ""
    // the tag filter (TagDocList::activeTags), [] for All Documents.  Single-select replaces the pick but keeps
    //  the default tag (at most default + one); multi-select (the rail's filter toggle) accumulates, and two
    //  or more tags split the grid into "matches all" over "matches some" (docs/agent/pinned-tags.md)
    property var activeTags: []
    property bool multiTagMode: false
    // a deleted tag drops out of the filter
    readonly property var liveActiveTags: activeTags.filter(id => tagIndex[id] !== undefined)
    readonly property string activeTag: liveActiveTags.length === 1 ? liveActiveTags[0] : ""
    function isTagActive(id) { return liveActiveTags.includes(id) }
    // TagDocList::toggleTagFilter
    function toggleTagFilter(id) {
        const wasActive = activeTags.includes(id)
        if (multiTagMode) {
            activeTags = wasActive ? activeTags.filter(other => other !== id) : activeTags.concat([id])
            return
        }
        const defaultId = defaultTagId !== "" && pinnedIds.includes(defaultTagId) ? defaultTagId : ""
        if (id === defaultId) {
            activeTags = wasActive ? activeTags.filter(other => other !== id) : activeTags.concat([id])
            return
        }
        const kept = defaultId !== "" && activeTags.includes(defaultId) ? [defaultId] : []
        activeTags = wasActive ? kept : kept.concat([id])
        railPicked()
    }
    // TagDocList::toggleMultiSelect: back in single-select, the default tag stays plus one other
    function toggleMultiTagMode() {
        multiTagMode = !multiTagMode
        if (multiTagMode || activeTags.length <= 1)
            return
        const defaultId = defaultTagId
        const other = activeTags.find(id => id !== defaultId)
        const kept = defaultId !== "" && activeTags.includes(defaultId) ? [defaultId] : []
        activeTags = other !== undefined ? kept.concat([other]) : kept
    }

    readonly property var tags: library ? library.tags : []
    // the rail's tag search (TagDocList::tagSearchQuery): while it has text the list is every tag whose name
    //  contains it (case-insensitive), flat like ugui's - no depth, no folds
    property string tagQuery: ""
    readonly property var railTags: {
        const wanted = tagQuery.trim().toLowerCase()
        if (wanted === "")
            return tags
        return tags.filter(tag => tag.name.toLowerCase().includes(wanted))
            .map(tag => ({ id: tag.id, name: tag.name, depth: 0, childCount: 0 }))
    }
    readonly property var docs: library ? library.docs : []
    readonly property var tagIndex: {
        const index = {}
        tags.forEach((tag, i) => index[tag.id] = i)
        return index
    }
    function tagName(id) {
        const i = tagIndex[id]
        return i === undefined ? "" : tags[i].name
    }
    // a tag and its subtags: the depth-first list runs on while it is deeper
    function subtree(id) {
        const start = tagIndex[id]
        if (start === undefined)
            return {}
        const ids = {}
        ids[id] = true
        for (let i = start + 1; i < tags.length && tags[i].depth > tags[start].depth; ++i)
            ids[tags[i].id] = true
        return ids
    }
    function docsUnder(id) {
        const ids = subtree(id)
        return docs.filter(doc => doc.tags.some(tagId => ids[tagId]))
    }
    readonly property var tagCounts: {
        const counts = {}
        for (const tag of tags)
            counts[tag.id] = docsUnder(tag.id).length
        return counts
    }
    readonly property var pinnedTags: pinnedIds.filter(id => tagIndex[id] !== undefined)

    // folded tags; a fold hides everything deeper below it
    property var collapsedTags: ({})
    // the rows under a folded ancestor, by id.  The list's model stays the unfiltered array and each row
    //  reads its fold from here, so a fold does not reset the model and the rows can animate away.
    readonly property var foldedTags: {
        const folded = {}
        let hideBelow = -1
        for (const tag of tags) {
            if (hideBelow >= 0 && tag.depth > hideBelow) {
                folded[tag.id] = true
                continue
            }
            hideBelow = tag.childCount > 0 && collapsedTags[tag.id] ? tag.depth : -1
        }
        return folded
    }
    function toggleFold(id) {
        const folds = Object.assign({}, collapsedTags)
        if (folds[id])
            delete folds[id]
        else
            folds[id] = true
        collapsedTags = folds
    }

    // the sort (the ugui document list's Sort menu, documentlist.cpp, config docListSort): 0 by name, 1 newest
    //  first; a tie or a missing date falls back to the name, case-insensitive, as there
    property int sortOrder: 1
    function setSortOrder(order) {
        canvas.setConfigInt("docListSort", order)
        sortOrder = order
    }
    function docBefore(first, second) {
        if (sortOrder === 1 && first.modified > 0 && second.modified > 0 && first.modified !== second.modified)
            return second.modified - first.modified
        const firstTitle = first.title.toLowerCase()
        const secondTitle = second.title.toLowerCase()
        return firstTitle < secondTitle ? -1 : firstTitle > secondTitle ? 1 : 0
    }

    // the documents of the search and the filter, in the sort order, as two groups (TagDocList::rebuildDocGrid):
    //  those matching every active tag (a tag matched by itself or a subtag), then those matching only some,
    //  more exact matches first (TagStore::matchFilter, partialMatchBefore).  One tag: all match it or none.
    readonly property var shownGroups: {
        const words = searchField.text.toLowerCase().split(/\s+/).filter(word => word !== "")
        const filterTags = liveActiveTags
        const subtrees = filterTags.map(id => subtree(id))
        const allGroup = []
        const someGroup = []
        for (const doc of docs) {
            const title = doc.title.toLowerCase()
            if (!words.every(word => title.includes(word)))
                continue
            let matched = 0
            let exact = 0
            for (let i = 0; i < filterTags.length; ++i) {
                if (doc.tags.some(tagId => subtrees[i][tagId]))
                    ++matched
                if (doc.tags.includes(filterTags[i]))
                    ++exact
            }
            if (matched === filterTags.length)
                allGroup.push(doc)
            else if (matched > 0)
                someGroup.push({ doc: doc, exact: exact })
        }
        const order = sortOrder   // a dependency of the binding
        allGroup.sort((first, second) => docBefore(first, second))
        someGroup.sort((first, second) => second.exact - first.exact || docBefore(first.doc, second.doc))
        return { all: allGroup, some: someGroup.map(entry => entry.doc) }
    }
    readonly property bool splitGrid: shownGroups.some.length > 0
    readonly property var shownDocs: shownGroups.all.concat(shownGroups.some)
    readonly property string filterTitle: liveActiveTags.length === 0 ? qsTr("All Documents")
        : liveActiveTags.map(id => tagName(id)).join(", ")

    // --- select mode (TagDocList::setSelectMode and the select bar; docs/agent/ui-floating-bar.md): the bar
    //  takes the FAB's place, a click picks a card, documents the filter or search hides drop out
    property bool selectMode: false
    property var selectedPaths: ({})
    readonly property int selectedCount: Object.keys(selectedPaths).length
    function setSelectMode(on) {
        selectMode = on
        selectedPaths = ({})
        addButton.menuOpen = false
    }
    function toggleSelected(path) {
        const picked = Object.assign({}, selectedPaths)
        if (picked[path])
            delete picked[path]
        else
            picked[path] = true
        selectedPaths = picked
    }
    function setAllSelected(selected) {
        const picked = {}
        if (selected)
            shownDocs.forEach(doc => picked[doc.path] = true)
        selectedPaths = picked
    }
    function selectedDocs() { return shownDocs.filter(doc => selectedPaths[doc.path]) }
    onShownDocsChanged: {
        if (selectedCount === 0)
            return
        const picked = {}
        shownDocs.forEach(doc => { if (selectedPaths[doc.path]) picked[doc.path] = true })
        selectedPaths = picked
    }
    // one confirmation for the lot, naming the document when there is just one (deleteSelectedDocs)
    function deleteSelected() {
        const picked = selectedDocs()
        if (picked.length === 0)
            return
        // the ugui library's words (TagDocList::deleteSelectedDocs), through its translations
        const message = picked.length === 1
            ? canvas.translate("Delete \"%s\"? This cannot be undone.").replace("%s", picked[0].title)
            : canvas.translate("Delete %d documents? This cannot be undone.").replace("%d", picked.length)
        confirmDialog.ask(canvas.translate("Delete Documents"), message, canvas.translate("Delete"), true, () => {
            const failed = canvas.deleteDocuments(picked.map(doc => doc.path))
            selectedPaths = ({})
            if (failed.length > 0)
                confirmDialog.ask(qsTr("Delete Documents"), qsTr("Unable to delete: %1").arg(failed.join(", ")),
                                  qsTr("OK"), false, null)
        })
    }
    // the tag menu for every selected document: ticked are the tags they all carry; a tick adds the tag to
    //  each, an untick takes it off each
    function selectedCommonTags() {
        const picked = selectedDocs()
        if (picked.length === 0)
            return []
        return picked[0].tags.filter(id => picked.every(doc => doc.tags.includes(id)))
    }
    function tagSelected(tagId, checked) {
        const entries = selectedDocs().map(doc => ({
            path: doc.path,
            tags: checked ? (doc.tags.includes(tagId) ? doc.tags : doc.tags.concat([tagId]))
                          : doc.tags.filter(id => id !== tagId)
        }))
        canvas.setDocumentsTags(entries)
    }
    function docMeta(doc) {
        const date = Qt.formatDate(new Date(doc.modified), Locale.ShortFormat)
        const names = doc.tags.map(id => tagName(id)).filter(name => name !== "")
        return names.length ? date + " · " + names.join(", ") : date
    }

    // --- actions ---
    function openDoc(doc) {
        if (canvas.openDocument(doc.path))
            documentOpened()
    }
    // Create Notebook, the ugui dialog's port; the tag being browsed is the notebook's to start with
    function newNotebook() {
        createNotebookDialog.ask(liveActiveTags.slice())
    }
    CreateNotebookDialog {
        id: createNotebookDialog
        canvas: home.canvas
        textDialog: home.textDialog
        tags: home.tags
        onCreated: home.documentOpened()
    }
    function renameDoc(doc) {
        textDialog.ask(qsTr("Rename Document"), doc.title, qsTr("Rename"), name => canvas.renameDocument(doc.path, name))
    }
    function deleteDoc(doc) {
        // the ugui library's words (TagDocList::deleteDoc): the file is removed for good, there is no trash
        confirmDialog.ask(canvas.translate("Delete Document"),
                          canvas.translate("Delete \"%s\"? This cannot be undone.").replace("%s", doc.title),
                          canvas.translate("Delete"), true, () => canvas.deleteDocument(doc.path))
    }
    function addTag(parentId) {
        textDialog.ask(parentId === "" ? qsTr("New Tag") : qsTr("New Subtag"), "", qsTr("Add"), name => {
            canvas.addTag(name, parentId)
            if (parentId !== "" && collapsedTags[parentId])
                toggleFold(parentId)
        })
    }
    function renameTag(id) {
        textDialog.ask(qsTr("Rename Tag"), tagName(id), qsTr("Rename"), name => canvas.renameTag(id, name))
    }
    function setPinned(id, pinned) {
        const ids = pinnedIds.filter(other => other !== id)
        if (pinned)
            ids.push(id)
        canvas.setConfigValue("pinnedTags", ids.join(","))
        // a tag that is not pinned is not the default either (the ugui menu offers it only on pinned tags)
        if (!pinned && defaultTagId === id)
            canvas.setConfigValue("defaultTag", "")
        reload()
    }
    function setDefault(id, isDefault) {
        canvas.setConfigValue("defaultTag", isDefault ? id : "")
        reload()
        // setting a default also turns it on (TagDocList::setTagDefault)
        if (isDefault && !activeTags.includes(id))
            activeTags = activeTags.concat([id])
    }

    // the tag menu's Delete, asked as the ugui menu asks: a tag with subtags keeps them (moved up) or takes
    //  them along; a subtag's documents that would drop out of its parent take the parent or lose the tag.
    //  A root tag without subtags goes at once.  Undo (the rail's button) brings back the last delete.
    property string tagUndoLabel: ""
    function deleteTag(id) {
        const i = tagIndex[id]
        if (i === undefined)
            return
        const tag = tags[i]
        const parentId = parentTagId(id)
        const finish = deleteChildren => {
            const tagged = parentId !== "" ? canvas.docsWithTagCount(id, deleteChildren) : 0
            if (tagged === 0) {
                doDeleteTag(id, deleteChildren, false)
                return
            }
            const parentName = tagName(parentId)
            choiceDialog.ask(qsTr("Delete Tag"),
                             qsTr("%1 document(s) are tagged “%2”. Tag them with “%3” instead, or remove the tag from them?")
                                 .arg(tagged).arg(tag.name).arg(parentName),
                             [qsTr("Tag “%1”").arg(parentName), qsTr("Remove Tag"), qsTr("Cancel")],
                             answer => { if (answer === 0 || answer === 1) doDeleteTag(id, deleteChildren, answer === 0) })
        }
        if (tag.childCount === 0) {
            finish(false)
            return
        }
        choiceDialog.ask(qsTr("Delete Tag"),
                         qsTr("“%1” has subtags. Delete just this tag and keep its subtags, or delete it along with all its subtags?")
                             .arg(tag.name),
                         [qsTr("Keep Subtags"), qsTr("Delete All"), qsTr("Cancel")],
                         answer => { if (answer === 0 || answer === 1) finish(answer === 1) })
    }
    function doDeleteTag(id, deleteChildren, retagDocs) {
        canvas.deleteTag(id, deleteChildren, retagDocs)
        tagUndoLabel = canvas.tagUndoLabel()
    }
    function undoTagDelete() {
        canvas.undoTagDelete()
        tagUndoLabel = canvas.tagUndoLabel()
    }
    // the tag above in the depth-first list, one level up
    function parentTagId(id) {
        const start = tagIndex[id]
        if (start === undefined || tags[start].depth === 0)
            return ""
        for (let i = start - 1; i >= 0; --i) {
            if (tags[i].depth < tags[start].depth)
                return tags[i].id
        }
        return ""
    }

    // Change Cover (TagDocList::changeCover): the cover picker at the card, a pick written into the document
    property var coverDoc: null
    property var coverPresets: []
    function changeCover(doc, anchorItem, pointX, pointY) {
        if (coverPresets.length === 0)
            coverPresets = canvas.newNotebookDefaults().covers || []
        coverDoc = doc
        coverPicker.seed = doc.cover !== undefined ? doc.cover : "transparent"
        coverPicker.openAt(anchorItem, pointX, pointY)
    }

    // --- the rail ---
    //  Docked beside the pane; on a phone the drawer's content (reparented, the same rows)
    Item {
        id: rail
        parent: home.compact ? railDrawer.contentItem : home
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: home.compact ? parent.width : Tokens.sidebarWidth

        Item {
            anchors.fill: parent
            anchors.leftMargin: Tokens.sidebarPaddingH
            anchors.rightMargin: Tokens.sidebarPaddingH
            // in the drawer there is no top bar above it to keep the rows off the edge
            anchors.topMargin: home.compact ? Tokens.sidebarPaddingH : Tokens.sidebarPaddingTop
            // clear of the home indicator, which counts toward the padding (the drawer adds the inset itself)
            anchors.bottomMargin: home.compact ? Tokens.sidebarPaddingBottom
                : Math.max(Tokens.sidebarPaddingBottom, home.safeInsetBottom)

            Column {
                id: fixedRows
                anchors.left: parent.left
                anchors.right: parent.right

                SidebarRow {
                    width: parent.width
                    label: qsTr("All Documents")
                    icon: "ic_menu_folder"
                    subtleText: home.docs.length
                    selected: home.liveActiveTags.length === 0
                    onClicked: {
                        home.activeTags = []
                        home.railPicked()
                    }
                }
                SectionHeader {
                    width: parent.width
                    visible: home.pinnedTags.length > 0
                    title: qsTr("Pinned")
                }
                Repeater {
                    model: home.pinnedTags
                    TagRow {
                        required property string modelData
                        width: fixedRows.width
                        tagId: modelData
                        label: home.tagName(modelData)
                    }
                }
                SectionHeader {
                    width: parent.width
                    title: qsTr("Tags")
                    buttonIcon: "ic_menu_plus"
                    onButtonClicked: home.addTag("")
                }
                // the tag search, a stadium under the header (the Sidebar's search field)
                Item {
                    width: parent.width
                    height: Tokens.searchFieldHeight + Tokens.searchFieldBelow
                    visible: home.tags.length > 0
                    T.TextField {
                        id: tagSearchField
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: Tokens.sectionHeaderPaddingStart
                        anchors.rightMargin: Tokens.sectionHeaderPaddingEnd
                        height: Tokens.searchFieldHeight
                        leftPadding: Tokens.searchFieldTextInset
                        rightPadding: tagSearchClear.visible ? Tokens.iconButtonSize + Tokens.buttonSpacing : Tokens.searchFieldIconInset
                        verticalAlignment: TextInput.AlignVCenter
                        color: Tokens.rowText
                        selectionColor: Tokens.textSelection
                        selectedTextColor: color
                        cursorDelegate: TextCaret {}
                        font.family: Tokens.fontFamily
                        font.pixelSize: Tokens.bodyMediumSize
                        onTextChanged: home.tagQuery = text
                        background: Rectangle {
                            radius: height / 2
                            color: Tokens.sidebarSearchField
                            border.width: tagSearchField.activeFocus ? 2 : 0
                            border.color: Tokens.fieldOutlineFocused
                        }
                        Text {
                            x: tagSearchField.leftPadding
                            anchors.verticalCenter: parent.verticalCenter
                            visible: tagSearchField.text === "" && !tagSearchField.preeditText
                            text: qsTr("Search tags")
                            color: Tokens.rowSubtle
                            font: tagSearchField.font
                        }
                        Icon {
                            x: Tokens.searchFieldIconInset
                            anchors.verticalCenter: parent.verticalCenter
                            name: "ic_menu_search2"
                            color: Tokens.searchFieldIcon
                            size: Tokens.iconSize
                        }
                        IconButton {
                            id: tagSearchClear
                            anchors.right: parent.right
                            anchors.rightMargin: Tokens.buttonSpacing
                            anchors.verticalCenter: parent.verticalCenter
                            visible: tagSearchField.text !== ""
                            icon: "ic_menu_cancel"
                            tooltip: home.canvas.translate("Clear")
                            contentColor: Tokens.rowSubtle
                            onClicked: {
                                tagSearchField.text = ""
                                tagSearchField.forceActiveFocus()
                            }
                        }
                        Keys.onEscapePressed: { text = ""; focus = false }
                    }
                }
            }

            ListView {
                id: tagList
                anchors.top: fixedRows.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: bottomRow.top
                anchors.bottomMargin: Tokens.sidebarPaddingH
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: home.railTags
                delegate: TagRow {
                    required property var modelData
                    width: ListView.view.width
                    tagId: modelData.id
                    label: modelData.name
                    level: modelData.depth
                    hasChildren: modelData.childCount > 0
                    expanded: !home.collapsedTags[modelData.id]
                    folded: home.tagQuery.trim() === "" && !!home.foldedTags[modelData.id]
                    onChevronClicked: home.toggleFold(modelData.id)
                }
            }
            Text {
                visible: home.tagQuery.trim() !== "" && home.railTags.length === 0
                anchors.top: fixedRows.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: Tokens.sectionHeaderPaddingStart
                anchors.rightMargin: Tokens.sectionHeaderPaddingStart
                wrapMode: Text.Wrap
                text: qsTr("No tags match “%1”.").arg(home.tagQuery.trim())
                color: Tokens.rowSubtle
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.bodyMediumSize
            }
            Text {
                visible: home.library !== null && home.tags.length === 0
                anchors.top: fixedRows.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: Tokens.sectionHeaderPaddingStart
                anchors.rightMargin: Tokens.sectionHeaderPaddingStart
                wrapMode: Text.Wrap
                text: qsTr("No tags yet. + adds one.")
                color: Tokens.rowSubtle
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.bodyMediumSize
            }

            Item {
                id: bottomRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: Tokens.iconButtonSize
                IconButton {
                    icon: "ic_menu_settings"
                    tooltip: home.canvas.translate("Settings")
                    onClicked: {
                        home.railPicked()
                        home.settingsClicked()
                    }
                }
                // the ugui sidebar's bottom row: undo the last tag delete (disabled while there is none), and
                //  multi-select of tags, on while selected
                Row {
                    anchors.right: parent.right
                    spacing: Tokens.buttonSpacing
                    IconButton {
                        icon: "ic_menu_undo"
                        tooltip: home.tagUndoLabel !== "" ? qsTr("Undo delete “%1”").arg(home.tagUndoLabel) : ""
                        enabled: home.tagUndoLabel !== ""
                        onClicked: home.undoTagDelete()
                    }
                    IconButton {
                        icon: "ic_menu_filter"
                        tooltip: home.canvas.translate("Multi-select Tags")
                        selected: home.multiTagMode
                        onClicked: home.toggleMultiTagMode()
                    }
                }
            }
        }
    }

    // --- the pane ---
    Rectangle {
        id: pane
        anchors.left: home.compact ? parent.left : rail.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.leftMargin: home.compact ? Tokens.paneMargin : 0
        anchors.rightMargin: Tokens.paneMargin
        anchors.bottomMargin: Tokens.paneMargin
        radius: Tokens.paneCorner
        color: Tokens.homePane

        Item {
            id: header
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: home.panePadding
            anchors.rightMargin: home.panePadding
            height: home.compact ? Tokens.homeHeaderHeightCompact : Tokens.homeHeaderHeight

            // the row of the title and its buttons: the whole header, or on a phone its top, the search under it
            Item {
                id: titleRow
                anchors.left: parent.left
                anchors.right: parent.right
                height: home.compact ? Tokens.homeHeaderHeightCompact - Tokens.searchFieldHeight - Tokens.searchFieldBelow
                    : Tokens.homeHeaderHeight
            }

            // a phone: the rail as a drawer, opened here
            IconButton {
                id: drawerButton
                visible: home.compact
                anchors.left: parent.left
                anchors.leftMargin: -Tokens.buttonSpacing - Tokens.sidebarPaddingH / 2
                anchors.verticalCenter: titleRow.verticalCenter
                icon: "menu"
                tooltip: qsTr("Tags and settings")
                contentColor: Tokens.homeSubtle
                onClicked: railDrawer.open()
            }

            // the title and the number of documents shown, on one baseline
            Item {
                anchors.left: home.compact ? drawerButton.right : parent.left
                anchors.leftMargin: home.compact ? Tokens.buttonSpacing : 0
                anchors.right: home.compact ? sortButton.left : selectButton.left
                anchors.rightMargin: home.compact ? Tokens.buttonSpacing : Tokens.homePanePadding
                anchors.verticalCenter: titleRow.verticalCenter
                height: headerTitle.height
                Text {
                    id: headerTitle
                    width: Math.min(implicitWidth, parent.width - headerCount.width - Tokens.homeCountGap)
                    text: home.filterTitle
                    elide: Text.ElideRight
                    color: Tokens.homeTitle
                    font.family: Tokens.titleFontFamily
                    font.variableAxes: { "wght": Tokens.titleWeight }
                    font.pixelSize: Tokens.homeTitleSize
                }
                Text {
                    id: headerCount
                    anchors.left: headerTitle.right
                    anchors.leftMargin: Tokens.homeCountGap
                    anchors.baseline: headerTitle.baseline
                    text: home.shownDocs.length
                    color: Tokens.homeSubtle
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.homeCountSize
                }
            }

            // Sort (the ugui document list's): Name / Last Modified
            IconButton {
                id: sortButton
                anchors.right: selectButton.left
                anchors.rightMargin: Tokens.buttonSpacing
                anchors.verticalCenter: titleRow.verticalCenter
                visible: home.library !== null
                icon: "sort"
                tooltip: home.canvas.translate("Sort")
                selected: sortMenu.visible
                contentColor: selected ? Tokens.textOnCurrent : Tokens.homeSubtle
                onClicked: sortMenu.openBelow(sortButton, true)
            }

            // select mode (the ugui library's Select FAB): on while selected; the bar's Done leaves it too
            IconButton {
                id: selectButton
                anchors.right: home.compact ? parent.right : searchField.left
                anchors.rightMargin: home.compact ? 0 : Tokens.buttonSpacing
                anchors.verticalCenter: titleRow.verticalCenter
                visible: home.library !== null
                icon: "ic_menu_multiselect"
                tooltip: home.canvas.translate("Select")
                selected: home.selectMode
                contentColor: selected ? Tokens.textOnCurrent : Tokens.homeSubtle
                onClicked: home.setSelectMode(!home.selectMode)
            }

            T.TextField {
                id: searchField
                anchors.right: parent.right
                // a phone: under the title, the header's whole width
                anchors.verticalCenter: home.compact ? undefined : titleRow.verticalCenter
                anchors.top: home.compact ? titleRow.bottom : undefined
                width: home.compact ? header.width : Math.min(Tokens.homeSearchWidth, header.width / 3)
                height: Tokens.searchFieldHeight
                leftPadding: Tokens.searchFieldTextInset
                rightPadding: clearButton.visible ? Tokens.iconButtonSize + Tokens.buttonSpacing : Tokens.searchFieldIconInset
                verticalAlignment: TextInput.AlignVCenter
                color: Tokens.homeTitle
                selectionColor: Tokens.textSelection
                selectedTextColor: color
                cursorDelegate: TextCaret {}
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.bodyMediumSize
                background: Rectangle {
                    radius: height / 2
                    color: Tokens.homeSearchField
                    border.width: searchField.activeFocus ? 2 : 0
                    border.color: Tokens.fieldOutlineFocused
                }
                Text {
                    x: searchField.leftPadding
                    anchors.verticalCenter: parent.verticalCenter
                    visible: searchField.text === "" && !searchField.preeditText
                    text: qsTr("Search documents")
                    color: Tokens.homeSubtle
                    font: searchField.font
                }
                Icon {
                    x: Tokens.searchFieldIconInset
                    anchors.verticalCenter: parent.verticalCenter
                    name: "ic_menu_search2"
                    color: Tokens.searchFieldIcon
                    size: Tokens.iconSize
                }
                IconButton {
                    id: clearButton
                    anchors.right: parent.right
                    anchors.rightMargin: Tokens.buttonSpacing
                    anchors.verticalCenter: parent.verticalCenter
                    visible: searchField.text !== ""
                    icon: "ic_menu_cancel"
                    tooltip: home.canvas.translate("Clear")
                    contentColor: Tokens.homeSubtle
                    onClicked: {
                        searchField.text = ""
                        searchField.forceActiveFocus()
                    }
                }
                Keys.onEscapePressed: { text = ""; focus = false }
            }

        }

        // The cards, in one group or, with two or more tags matched only in part, two: "Matches all selected
        //  tags" over a rule and "Matches some selected tags" (TagDocList::rebuildDocGrid).  A GridView has no
        //  sections, so the groups are Grids in a Flickable; the ring outside a picked card needs the margin
        //  the content is moved in by.
        Flickable {
            id: grid
            anchors.top: header.bottom
            anchors.topMargin: Tokens.cardTextGap - Tokens.cardRingWidth
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            // the gap after each card is in its cell: the padding at the end is short by one gap
            anchors.leftMargin: home.panePadding - Tokens.cardRingWidth
            anchors.rightMargin: home.panePadding - home.cardGap
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            // the last row can scroll clear of the FAB or the select bar
            contentHeight: groups.height + Tokens.fabSize + Tokens.fabMargin + home.floatingBottomMargin
            readonly property int count: home.shownDocs.length
            readonly property real cellsWidth: width - Tokens.cardRingWidth
            readonly property int columns: Math.max(1, Math.floor(cellsWidth / (home.cardMinWidth + home.cardGap)))
            readonly property real cellWidth: Math.floor(cellsWidth / columns)
            readonly property real cellHeight: Math.round((cellWidth - home.cardGap) * Tokens.cardAspect)
                + Tokens.cardTextGap + Tokens.cardTextHeight + home.cardGap

            Column {
                id: groups
                x: Tokens.cardRingWidth
                y: Tokens.cardRingWidth
                width: grid.cellsWidth
                GroupLabel {
                    visible: home.splitGrid && home.shownGroups.all.length > 0
                    text: qsTr("Matches all selected tags")
                }
                CardGrid { docs: home.shownGroups.all }
                Rectangle {
                    visible: home.splitGrid
                    width: parent.width - home.cardGap
                    height: 1
                    color: Tokens.cardOutline
                }
                GroupLabel {
                    visible: home.splitGrid
                    text: qsTr("Matches some selected tags")
                }
                CardGrid { docs: home.shownGroups.some }
            }
        }

        Text {
            visible: grid.count === 0
            anchors.centerIn: grid
            width: Math.min(grid.width, Tokens.homeSearchWidth * 1.5)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: home.library === null ? qsTr("No library folder. Choose one in Settings, under Library.")
                : searchField.text !== "" ? qsTr("No documents match “%1”.").arg(searchField.text)
                : home.liveActiveTags.length > 0 ? qsTr("No documents with this tag.")
                : qsTr("No documents yet. New Notebook creates one.")
            color: Tokens.homeSubtle
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyMediumSize
        }
    }

    // --- adding: a split FAB.  New Notebook, by far the most common, is one tap; the chevron opens the rest
    //  (the ugui library's Import and Open Whiteboard FABs).  It replaced a FAB menu, which put a second tap
    //  in front of New Notebook (user decision 2026-12-08); FabMenu.qml is kept for a screen of equal actions
    SplitFab {
        id: addButton
        parent: pane
        bottomMargin: home.floatingBottomMargin
        // a mode swaps the controls: the select bar stands here while selecting
        visible: home.library !== null && !home.selectMode
        text: qsTr("New Notebook")
        icon: "ic_menu_file_plus"
        onClicked: home.newNotebook()
        menuItems: [
            // one Import: the formats and the options that shape an import together (ImportMenu.qml), as the
            //  ugui library's Import popup
            { text: qsTr("Import…"), icon: "ic_menu_import", onTriggered: () => importMenu.openAbove(addButton.anchorItem) },
            { text: qsTr("Join Whiteboard"), icon: "group_add", onTriggered: () => home.joinWhiteboard() }
        ]
    }

    // The select bar (TagDocList's, docs/agent/ui-floating-bar.md, drawn as connected toolbars like the Pages
    //  view's PageSelectBar): the count at a fixed width, Select All, Select None, Tag, Delete, then Done -
    //  last, always enabled.  Buttons that would do nothing are disabled, not hidden.
    Row {
        id: selectBar
        parent: pane
        visible: home.selectMode
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        // a phone: centred in the pane, which is barely wider than the bar
        anchors.rightMargin: home.compact ? Math.max(0, Math.floor((parent.width - width) / 2)) : Tokens.fabMargin
        anchors.bottomMargin: home.floatingBottomMargin
        spacing: Tokens.segmentGap

        ToolbarSegment {
            joinRight: true
            Item {
                width: home.compact ? Tokens.homeSelectLabelWidthCompact : Tokens.homeSelectLabelWidth
                height: Tokens.buttonSize
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: Tokens.rowPaddingH
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: home.selectedCount > 0 ? qsTr("%1 selected").arg(home.selectedCount) : qsTr("Select documents")
                    color: Tokens.selectBarText
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.labelLargeSize
                    font.weight: Tokens.labelLargeWeight
                }
            }
        }
        ToolbarSegment {
            joinLeft: true
            joinRight: true
            BarButton {
                icon: "ic_menu_select_all"
                // the ugui library's select bar labels (tagdoclist.cpp)
                tooltip: home.canvas.translate("Select All")
                enabled: home.selectedCount < home.shownDocs.length
                onClicked: home.setAllSelected(true)
            }
            BarButton {
                icon: "ic_menu_select_none"
                tooltip: home.canvas.translate("Select None")
                enabled: home.selectedCount > 0
                onClicked: home.setAllSelected(false)
            }
            BarButton {
                id: tagSelectedButton
                icon: "ic_tag"
                tooltip: home.canvas.translate("Manage Tags...")
                enabled: home.selectedCount > 0
                onClicked: selectedTagsMenu.openAbove(tagSelectedButton, true)
            }
            BarButton {
                icon: "ic_menu_discard"
                danger: true
                tooltip: home.canvas.translate("Delete")
                enabled: home.selectedCount > 0
                onClicked: home.deleteSelected()
            }
        }
        ToolbarSegment {
            joinLeft: true
            BarButton {
                icon: "ic_menu_cancel"
                tooltip: home.canvas.translate("Done")
                onClicked: home.setSelectMode(false)
            }
        }
    }

    FileDialog {
        id: importDialog
        popupType: T.Popup.Item   // Qt's own dialog inside the window: a separate one crashed Xwayland on close
        property string kind: "document"
        title: kind === "pdf" ? qsTr("Import PDF") : kind === "noteful" ? qsTr("Import Noteful") : qsTr("Import Document")
        fileMode: FileDialog.OpenFile
        nameFilters: kind === "pdf" ? [qsTr("PDF files (*.pdf)")]
            : kind === "noteful" ? [qsTr("Noteful notebooks (*.noteful *.zip)")]
            : [qsTr("Sumi documents (*.svgz *.svg *.html *.htm)")]
        onAccepted: {
            const docPath = home.canvas.importFile(kind, selectedFile)
            if (docPath !== "" && home.canvas.openDocument(docPath))
                home.documentOpened()
        }
    }
    function pickImport(kind) {
        importDialog.kind = kind
        importDialog.open()
    }
    // the core's Open Whiteboard (it saves or asks about the active document, which the whiteboard replaces),
    //  then WhiteboardDialog in join mode; Main.qml leaves the home screen once it has joined
    // the core's openSharedDoc, as the ugui library's Open Whiteboard: no notebook needs to be open (the
    //  joined whiteboard takes the active document's place, an untitled one at start).  It is only turned away
    //  while the core is inside another call (a message box waiting)
    function joinWhiteboard() {
        if (!canvas.requestWhiteboard(false))
            notice(qsTr("Join Whiteboard isn't available right now"))
    }

    // --- menus ---
    ImportMenu {
        id: importMenu
        canvas: home.canvas
        onPicked: kind => home.pickImport(kind)
    }

    // the sort order: one ticked, a tap picks it (and is kept in the config, as ugui's)
    MenuPopup {
        id: sortMenu
        canvas: home.canvas
        groups: [[
            { text: home.canvas.translate("Name"), icon: "", checked: home.sortOrder === 0,
              onTriggered: () => home.setSortOrder(0) },
            { text: home.canvas.translate("Last Modified"), icon: "", checked: home.sortOrder === 1,
              onTriggered: () => home.setSortOrder(1) }
        ]]
    }

    MenuPopup {
        id: docMenu
        canvas: home.canvas
        minWidth: Tokens.homeMenuMinWidth
        property var doc: null
        property Item anchorItem: null
        property point anchorPoint
        // the ugui card menu: Manage Tags, Change Cover, Rename, Delete; Open first, Select starts select mode
        //  with this card picked
        groups: doc ? [[
            { text: qsTr("Open"), icon: "ic_menu_document", onTriggered: () => home.openDoc(docMenu.doc) },
            { text: qsTr("Select"), icon: "ic_menu_multiselect", onTriggered: () => {
                home.setSelectMode(true)
                home.toggleSelected(docMenu.doc.path)
            } }
        ], [
            { text: qsTr("Manage Tags…"), icon: "ic_tag", onTriggered: () => {
                docTagsMenu.doc = docMenu.doc
                docTagsMenu.openAt(docMenu.anchorItem, docMenu.anchorPoint.x, docMenu.anchorPoint.y)
            } },
            { text: qsTr("Change Cover…"), icon: "ic_menu_add_color", onTriggered: () =>
                home.changeCover(docMenu.doc, docMenu.anchorItem, docMenu.anchorPoint.x, docMenu.anchorPoint.y) },
            { text: qsTr("Rename"), icon: "ic_menu_editbox", onTriggered: () => home.renameDoc(docMenu.doc) }
        ], [
            { text: qsTr("Delete"), icon: "ic_menu_discard", danger: true, onTriggered: () => home.deleteDoc(docMenu.doc) }
        ]] : []
    }

    // the document's tags in the tag menu (search, a short scrolling tree, create by typing): the ugui card
    //  menu's Manage Tags popup.  Each tick is saved into the document at once and the menu stays open
    TagMenu {
        id: docTagsMenu
        canvas: home.canvas
        property var doc: null
        label: doc ? doc.title : ""
        onAboutToShow: checkedIds = doc ? doc.tags.slice() : []
        onToggled: if (doc) canvas.setDocumentTags(doc.path, checkedIds)
    }

    // the select bar's Tag: the same menu for every selected document (tagSelected)
    TagMenu {
        id: selectedTagsMenu
        canvas: home.canvas
        label: home.selectedCount === 1 ? qsTr("Tags of 1 document") : qsTr("Tags of %1 documents").arg(home.selectedCount)
        onAboutToShow: checkedIds = home.selectedCommonTags()
        onToggled: (tagId, checked) => home.tagSelected(tagId, checked)
    }

    // Change Cover: the Create Notebook picker plus No Cover, at the card
    CoverPicker {
        id: coverPicker
        canvas: home.canvas
        covers: home.coverPresets
        allowNone: true
        onPicked: pickedSeed => {
            if (home.coverDoc)
                home.canvas.setDocumentCover(home.coverDoc.path, pickedSeed)
        }
    }

    // the tag delete's questions (three buttons each), as the core's message boxes look
    MessageDialog {
        id: choiceDialog
        property var callback: null
        function ask(titleText, messageText, labels, onAnswer) {
            callback = onAnswer
            show(1, 0, titleText, messageText, labels)
        }
        onAnswered: (id, buttonIndex) => {
            const answerCallback = callback
            callback = null
            if (answerCallback)
                answerCallback(buttonIndex)
        }
    }

    // Escape leaves select mode, unless a popup of this screen is up (its own Escape closes it)
    Shortcut {
        sequence: "Escape"
        enabled: home.visible && home.selectMode && !docMenu.visible && !docTagsMenu.visible
                 && !selectedTagsMenu.visible && !coverPicker.visible && !choiceDialog.visible
                 && !home.confirmDialog.visible && !home.textDialog.visible && !tagMenu.visible
        onActivated: home.setSelectMode(false)
    }

    MenuPopup {
        id: tagMenu
        canvas: home.canvas
        minWidth: Tokens.homeMenuMinWidth
        property string tagId: ""
        readonly property bool pinned: home.pinnedIds.includes(tagId)
        groups: tagId !== "" ? [[
            { text: qsTr("New Subtag"), icon: "ic_menu_plus", onTriggered: () => home.addTag(tagMenu.tagId) },
            { text: qsTr("Rename"), icon: "ic_menu_editbox", onTriggered: () => home.renameTag(tagMenu.tagId) }
        ], [
            { text: tagMenu.pinned ? qsTr("Unpin") : qsTr("Pin"), icon: "ic_menu_pin",
              onTriggered: () => home.setPinned(tagMenu.tagId, !tagMenu.pinned) },
            { text: qsTr("Active by Default"), checked: home.defaultTagId === tagMenu.tagId, enabled: tagMenu.pinned,
              onTriggered: () => home.setDefault(tagMenu.tagId, home.defaultTagId !== tagMenu.tagId) }
        ], [
            // after the menu has closed: the questions are dialogs of their own
            { text: qsTr("Delete"), icon: "ic_menu_discard", danger: true,
              onTriggered: () => { const id = tagMenu.tagId; Qt.callLater(() => home.deleteTag(id)) } }
        ]] : []
    }

    // one group of cards: a click opens the document, or picks it in select mode
    component CardGrid: Grid {
        id: cardGrid
        property var docs: []
        visible: docs.length > 0
        columns: grid.columns
        Repeater {
            model: cardGrid.docs
            Item {
                id: cell
                required property var modelData
                width: grid.cellWidth
                height: grid.cellHeight
                DocumentCard {
                    id: docCard
                    width: cell.width - home.cardGap
                    title: cell.modelData.title
                    meta: home.docMeta(cell.modelData)
                    path: cell.modelData.path
                    modified: cell.modelData.modified
                    cover: cell.modelData.cover
                    coverBand: cell.modelData.coverBand
                    selectMode: home.selectMode
                    checked: !!home.selectedPaths[cell.modelData.path]
                    onClicked: {
                        if (home.selectMode)
                            home.toggleSelected(cell.modelData.path)
                        else
                            home.openDoc(cell.modelData)
                    }
                    onMenuRequested: (pointX, pointY) => {
                        docMenu.doc = cell.modelData
                        docMenu.anchorItem = docCard
                        docMenu.anchorPoint = Qt.point(pointX, pointY)
                        docMenu.openAt(docCard, pointX, pointY)
                    }
                }
            }
        }
    }

    // the caption over a group when the grid is split
    component GroupLabel: Text {
        height: Tokens.homeGroupLabelHeight
        verticalAlignment: Text.AlignVCenter
        color: Tokens.homeSubtle
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.labelLargeSize
        font.weight: Tokens.labelLargeWeight
    }

    // a tag in the rail: selects the filter, its menu edits the tag
    component TagRow: SidebarRow {
        id: tagRow
        property string tagId: ""
        icon: "ic_tag"
        subtleText: home.tagCounts[tagId] || ""
        selected: home.isTagActive(tagId)
        extras: [{ icon: "ic_menu_overflow", onClicked: () => openMenu(width - Tokens.rowHeight, height) }]
        function openMenu(pointX, pointY) {
            tagMenu.tagId = tagId
            tagMenu.openAt(tagRow, pointX, pointY)
        }
        onClicked: home.toggleTagFilter(tagId)
        onMenuRequested: (pointX, pointY) => openMenu(pointX, pointY)
    }

    // Hiki's section header: a label and an optional trailing button
    component SectionHeader: Item {
        id: sectionHeader
        property string title: ""
        property string buttonIcon: ""
        signal buttonClicked()
        height: Tokens.sectionHeaderPaddingTop + Tokens.sectionHeaderButtonSize + Tokens.sectionHeaderPaddingBottom
        Text {
            anchors.left: parent.left
            anchors.leftMargin: Tokens.sectionHeaderPaddingStart
            anchors.verticalCenter: headerButton.verticalCenter
            text: sectionHeader.title
            color: Tokens.sectionHeaderText
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
        Item {
            id: headerButton
            visible: sectionHeader.buttonIcon !== ""
            anchors.right: parent.right
            anchors.rightMargin: Tokens.sectionHeaderPaddingEnd
            y: Tokens.sectionHeaderPaddingTop
            width: Tokens.sectionHeaderButtonSize
            height: width
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: Tokens.sectionHeaderText
                opacity: headerMouse.pressed ? Tokens.pressedStateOpacity : headerMouse.containsMouse ? Tokens.hoverStateOpacity : 0
            }
            Icon {
                anchors.centerIn: parent
                name: sectionHeader.buttonIcon
                size: Tokens.sectionHeaderIconSize
                color: Tokens.sectionHeaderText
            }
            MouseArea {
                id: headerMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: sectionHeader.buttonClicked()
            }
        }
    }
}

import QtQuick
import QtQuick.Templates as T
import QtQuick.Dialogs
import Sumi

// The home screen (docs/agent/qt-spike.md "Home screen"): Hiki's main screen (hiki/docs/ui-sidebar.md) with
//  the library in it.  The rail on the window surface is the ugui library's sidebar: All Documents, the
//  pinned tags, then the tag tree (a tag filters to itself and its subtags; docs/agent/pinned-tags.md).
//  The rounded pane holds the documents of the filter as a grid of cards, newest first, under a header
//  with the filter's name and a search field; a FAB menu adds (New Notebook, the imports, Join Whiteboard).
Rectangle {
    id: home

    required property SumiCanvas canvas
    required property TextDialog textDialog
    required property ConfirmDialog confirmDialog
    signal documentOpened()
    signal settingsClicked()

    color: Tokens.windowFrame

    // takes the presses that miss a control, so none reaches the canvas underneath
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    // --- data ---
    property var library: null
    function reload() {
        library = canvas.library()
        pinnedIds = parseIds(canvas.configValueText("pinnedTags"))
        defaultTagId = String(canvas.configValueText("defaultTag") || "")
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
                home.activeTag = home.defaultTagId
        }
    }

    function parseIds(text) {
        return text ? String(text).split(",").filter(id => id !== "") : []
    }
    property var pinnedIds: []
    property string defaultTagId: ""
    property string activeTag: ""          // "": All Documents

    readonly property var tags: library ? library.tags : []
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

    readonly property var shownDocs: {
        const words = searchField.text.toLowerCase().split(/\s+/).filter(word => word !== "")
        const pool = activeTag === "" ? docs : docsUnder(activeTag)
        return pool.filter(doc => {
            const title = doc.title.toLowerCase()
            return words.every(word => title.includes(word))
        }).sort((first, second) => second.modified - first.modified)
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
        createNotebookDialog.ask(activeTag !== "" ? [activeTag] : [])
    }
    CreateNotebookDialog {
        id: createNotebookDialog
        canvas: home.canvas
        textDialog: home.textDialog
        tags: home.tags
        onCreated: home.documentOpened()
    }
    function toggleDocTag(doc, tagId) {
        const ids = doc.tags.includes(tagId) ? doc.tags.filter(id => id !== tagId) : doc.tags.concat([tagId])
        canvas.setDocumentTags(doc.path, ids)
    }
    function renameDoc(doc) {
        textDialog.ask(qsTr("Rename Document"), doc.title, qsTr("Rename"), name => canvas.renameDocument(doc.path, name))
    }
    function deleteDoc(doc) {
        confirmDialog.ask(qsTr("Delete “%1”?").arg(doc.title), qsTr("The document is deleted from the library folder."),
                          qsTr("Delete"), true, () => canvas.deleteDocument(doc.path))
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
    }

    // --- the rail ---
    Item {
        id: rail
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: Tokens.sidebarWidth

        Item {
            anchors.fill: parent
            anchors.leftMargin: Tokens.sidebarPaddingH
            anchors.rightMargin: Tokens.sidebarPaddingH
            anchors.topMargin: Tokens.sidebarPaddingTop
            anchors.bottomMargin: Tokens.sidebarPaddingBottom

            Column {
                id: fixedRows
                anchors.left: parent.left
                anchors.right: parent.right

                SidebarRow {
                    width: parent.width
                    label: qsTr("All Documents")
                    icon: "ic_menu_folder"
                    subtleText: home.docs.length
                    selected: home.activeTag === ""
                    onClicked: home.activeTag = ""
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
                model: home.tags
                delegate: TagRow {
                    required property var modelData
                    width: ListView.view.width
                    tagId: modelData.id
                    label: modelData.name
                    level: modelData.depth
                    hasChildren: modelData.childCount > 0
                    expanded: !home.collapsedTags[modelData.id]
                    folded: !!home.foldedTags[modelData.id]
                    onChevronClicked: home.toggleFold(modelData.id)
                }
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
                    onClicked: home.settingsClicked()
                }
            }
        }
    }

    // --- the pane ---
    Rectangle {
        id: pane
        anchors.left: rail.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.rightMargin: Tokens.paneMargin
        anchors.bottomMargin: Tokens.paneMargin
        radius: Tokens.paneCorner
        color: Tokens.homePane

        Item {
            id: header
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: Tokens.homePanePadding
            anchors.rightMargin: Tokens.homePanePadding
            height: Tokens.homeHeaderHeight

            // the title and the number of documents shown, on one baseline
            Item {
                anchors.left: parent.left
                anchors.right: searchField.left
                anchors.rightMargin: Tokens.homePanePadding
                anchors.verticalCenter: parent.verticalCenter
                height: headerTitle.height
                Text {
                    id: headerTitle
                    width: Math.min(implicitWidth, parent.width - headerCount.width - Tokens.homeCountGap)
                    text: home.activeTag === "" ? qsTr("All Documents") : home.tagName(home.activeTag)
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

            T.TextField {
                id: searchField
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(Tokens.homeSearchWidth, header.width / 3)
                height: Tokens.searchFieldHeight
                leftPadding: Tokens.searchFieldTextInset
                rightPadding: clearButton.visible ? Tokens.iconButtonSize + Tokens.buttonSpacing : Tokens.searchFieldIconInset
                verticalAlignment: TextInput.AlignVCenter
                color: Tokens.homeTitle
                selectionColor: Qt.alpha(Tokens.fieldOutlineFocused, 0.4)
                selectedTextColor: Tokens.homeTitle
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
                    color: Tokens.homeSubtle
                    size: Tokens.iconSize
                }
                IconButton {
                    id: clearButton
                    anchors.right: parent.right
                    anchors.rightMargin: Tokens.buttonSpacing
                    anchors.verticalCenter: parent.verticalCenter
                    visible: searchField.text !== ""
                    icon: "ic_menu_cancel"
                    contentColor: Tokens.homeSubtle
                    onClicked: {
                        searchField.text = ""
                        searchField.forceActiveFocus()
                    }
                }
                Keys.onEscapePressed: { text = ""; focus = false }
            }

        }

        GridView {
            id: grid
            anchors.top: header.bottom
            anchors.topMargin: Tokens.cardTextGap
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            // the gap after each card is in its cell: the padding at the end is short by one gap
            anchors.leftMargin: Tokens.homePanePadding
            anchors.rightMargin: Tokens.homePanePadding - Tokens.cardGap
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            // the last row can scroll clear of the FAB
            bottomMargin: Tokens.fabSize + 2 * Tokens.fabMargin
            readonly property int columns: Math.max(1, Math.floor(width / (Tokens.cardMinWidth + Tokens.cardGap)))
            cellWidth: Math.floor(width / columns)
            cellHeight: Math.round((cellWidth - Tokens.cardGap) * Tokens.cardAspect) + Tokens.cardTextGap
                        + Tokens.cardTextHeight + Tokens.cardGap
            model: home.shownDocs
            delegate: Item {
                id: cell
                required property var modelData
                width: grid.cellWidth
                height: grid.cellHeight
                DocumentCard {
                    id: docCard
                    width: cell.width - Tokens.cardGap
                    title: cell.modelData.title
                    meta: home.docMeta(cell.modelData)
                    path: cell.modelData.path
                    modified: cell.modelData.modified
                    cover: cell.modelData.cover
                    coverBand: cell.modelData.coverBand
                    onClicked: home.openDoc(cell.modelData)
                    onMenuRequested: (pointX, pointY) => {
                        docMenu.doc = cell.modelData
                        docMenu.anchorItem = docCard
                        docMenu.anchorPoint = Qt.point(pointX, pointY)
                        docMenu.openAt(docCard, pointX, pointY)
                    }
                }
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
                : home.activeTag !== "" ? qsTr("No documents with this tag.")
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
        visible: home.library !== null
        text: qsTr("New Notebook")
        icon: "ic_menu_file_plus"
        onClicked: home.newNotebook()
        menuItems: [
            { text: qsTr("Import Document"), icon: "ic_menu_import", onTriggered: () => home.pickImport("document") },
            { text: qsTr("Import PDF"), icon: "ic_menu_pdf", enabled: home.canvas.pdfImportAvailable(),
              onTriggered: () => home.pickImport("pdf") },
            { text: qsTr("Import Noteful"), icon: "folder_zip", onTriggered: () => home.pickImport("noteful") },
            { text: qsTr("Join Whiteboard"), icon: "group_add", onTriggered: () => home.joinWhiteboard() }
        ]
    }

    FileDialog {
        id: importDialog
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
    function joinWhiteboard() {
        textDialog.ask(qsTr("Join Whiteboard"), "", qsTr("Join"), name => {
            if (canvas.joinWhiteboard(name))
                documentOpened()
        })
    }

    // --- menus ---
    MenuPopup {
        id: docMenu
        canvas: home.canvas
        minWidth: Tokens.homeMenuMinWidth
        property var doc: null
        property Item anchorItem: null
        property point anchorPoint
        groups: doc ? [[
            { text: qsTr("Open"), icon: "ic_menu_document", onTriggered: () => home.openDoc(docMenu.doc) },
            { text: qsTr("Rename"), icon: "ic_menu_editbox", onTriggered: () => home.renameDoc(docMenu.doc) },
            { text: qsTr("Tags…"), icon: "ic_tag", enabled: home.tags.length > 0, onTriggered: () => {
                docTagsMenu.doc = docMenu.doc
                docTagsMenu.openAt(docMenu.anchorItem, docMenu.anchorPoint.x, docMenu.anchorPoint.y)
            } }
        ], [
            { text: qsTr("Delete"), icon: "ic_menu_discard", danger: true, onTriggered: () => home.deleteDoc(docMenu.doc) }
        ]] : []
    }

    // the document's tags as a checklist (the ugui library's tag popup), indented as the tree; each pick is
    //  saved into the document at once, as there
    MenuPopup {
        id: docTagsMenu
        canvas: home.canvas
        minWidth: Tokens.dropdownMinWidth
        property var doc: null
        groups: doc ? [home.tags.map(tag => ({
            text: "\u2003".repeat(tag.depth) + tag.name,
            checked: docTagsMenu.doc.tags.includes(tag.id),
            onTriggered: () => home.toggleDocTag(docTagsMenu.doc, tag.id)
        }))] : []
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
        ]] : []
    }

    // a tag in the rail: selects the filter, its menu edits the tag
    component TagRow: SidebarRow {
        id: tagRow
        property string tagId: ""
        icon: "ic_tag"
        subtleText: home.tagCounts[tagId] || ""
        selected: home.activeTag === tagId
        extras: [{ icon: "ic_menu_overflow", onClicked: () => openMenu(width - Tokens.rowHeight, height) }]
        function openMenu(pointX, pointY) {
            tagMenu.tagId = tagId
            tagMenu.openAt(tagRow, pointX, pointY)
        }
        onClicked: home.activeTag = tagId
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

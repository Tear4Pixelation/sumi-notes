import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Sumi

// The sidebar (docs/agent/sidebar.md; Hiki's sidebar, hiki/docs/ui-sidebar.md): the document's outline, its
//  layers or its pages (PagesView: thumbnails, select mode, drag to move, exports).  Pinned, it is a column on the window surface beside the canvas pane (Main.qml); floating,
//  an elevated panel over the canvas.  The top row picks the view (a connected button group, the whole
//  width: Pages joins it later); a section header names the view with its "+"; the rows are Hiki's tree
//  rows (SidebarRow); the bottom row has pin and side at one end and close (an x) at the other (user
//  decisions).
//  Outline: a row jumps to its page, its chevron folds its children, its menu renames, moves to the top
//  level or deletes the entry (never the page).  Layers, top first: a row makes the layer current, lock and
//  visibility sit on the row, its menu renames, moves or deletes (the ink moves to the current layer).
//  Dragging a row (as the ugui sidebar's RowDrag): a layer takes the place of the row it is dropped on (a bar
//  shows where, one undo step); an outline entry nests under the row it is dropped on, outdents when that row
//  is its own parent, and goes to the top level when dropped below the last row (one undo step).  The search
//  button (bottom row) opens a field that filters the entries, layers or tabs by name.
Item {
    id: sidebar

    required property SumiCanvas canvas
    required property TextDialog textDialog
    // the Pages view's select mode and actions, shared by the pinned and the floating sidebar
    required property PagesController pagesController
    property bool pinned: true
    // false in a phone's drawer, which is never pinned: no pin button
    property bool pinnable: true
    property bool onLeft: true
    property string view: "outline"   // "outline" | "layers" | "pages" | "tabs"
    // the Tabs view is the ugui sidebar's, and with the top tab bar showing the bar replaces it
    //  (top-tab-bar.md): the stored view falls back to the outline while the bar is on
    readonly property string shownView: view === "tabs" && canvas.editorTabBar ? "outline" : view
    readonly property int viewCount: canvas.editorTabBar ? 3 : 4
    signal viewPicked(string view)
    // the Tabs view's + : the library (ugui opens it too)
    signal libraryRequested()
    signal pinToggled()
    signal sideToggled()
    signal closeClicked()
    // a row took the user somewhere: a floating sidebar gets out of the way
    signal navigated()

    // the bottom row's search: a query filters the outline, the layers and the tabs (not the pages)
    property bool searchOpen: false
    property string searchQuery: ""
    function matchesSearch(text) {
        return searchQuery === "" || text.toLowerCase().includes(searchQuery.toLowerCase())
    }
    // a drag in progress on a row of the outline (the page being moved, where it would land: a page,
    //  -1 the top level, -2 nowhere) or of the layers (display rows, -1 none)
    property int outlineDragSource: -1
    property int outlineDropTarget: -2
    property int layerDragSource: -1
    property int layerDragTarget: -1
    readonly property bool rowDragging: outlineDragSource >= 0 || layerDragSource >= 0
    onShownViewChanged: { searchQuery = ""; searchField.text = "" }

    // the floating panel; pinned, the window surface shows through
    Rectangle {
        anchors.fill: parent
        visible: !sidebar.pinned
        radius: Tokens.sidebarFloatingCorner
        color: Tokens.floatingSidebar
        layer.enabled: visible
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Tokens.shadow
            shadowVerticalOffset: Tokens.menuShadowOffsetY
            shadowBlur: 1.0
            blurMax: Tokens.menuShadowBlur
        }
    }
    // takes the presses between rows, so none reaches the canvas under a floating panel
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    Item {
        id: content
        anchors.fill: parent
        anchors.leftMargin: Tokens.sidebarPaddingH
        anchors.rightMargin: Tokens.sidebarPaddingH
        // docked under the top bar, which has its own space below; floating or in a phone's drawer, the panel's padding
        anchors.topMargin: sidebar.pinned && sidebar.pinnable ? Tokens.sidebarPaddingTop : Tokens.sidebarPaddingH
        anchors.bottomMargin: Tokens.sidebarPaddingBottom

        // --- top row: the views ---
        Item {
            id: topRow
            anchors.left: parent.left
            anchors.right: parent.right
            height: Tokens.toolbarHeight

            Row {
                id: views
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: Tokens.segmentGap
                readonly property real segmentWidth: (width - (sidebar.viewCount - 1) * spacing) / sidebar.viewCount
                // four views do not fit with their names: the others shrink to their icon, the current one
                //  keeps its name and takes the room
                readonly property bool compact: sidebar.viewCount > 3
                function widthOf(active) {
                    return !compact ? segmentWidth
                        : active ? width - (sidebar.viewCount - 1) * (Tokens.iconButtonSize + spacing) : Tokens.iconButtonSize
                }
                ViewSegment {
                    width: views.widthOf(active)
                    text: qsTr("Outline")
                    icon: "ic_menu_outline"
                    active: sidebar.shownView === "outline"
                    joinRight: true
                    onClicked: sidebar.viewPicked("outline")
                }
                ViewSegment {
                    width: views.widthOf(active)
                    text: qsTr("Layers")
                    icon: "ic_menu_pagesel"
                    active: sidebar.shownView === "layers"
                    joinLeft: true
                    joinRight: true
                    onClicked: sidebar.viewPicked("layers")
                }
                ViewSegment {
                    width: views.widthOf(active)
                    text: qsTr("Pages")
                    icon: "ic_menu_pages"
                    active: sidebar.shownView === "pages"
                    joinLeft: true
                    joinRight: sidebar.viewCount > 3
                    onClicked: sidebar.viewPicked("pages")
                }
                ViewSegment {
                    visible: sidebar.viewCount > 3
                    width: visible ? views.widthOf(active) : 0
                    text: qsTr("Tabs")
                    icon: "ic_menu_tabs"
                    active: sidebar.shownView === "tabs"
                    joinLeft: true
                    onClicked: sidebar.viewPicked("tabs")
                }
            }
        }

        // --- bottom row: pin and side at the start, close at the end ---
        Item {
            id: bottomRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: Tokens.iconButtonSize
            Row {
                spacing: Tokens.topBarSpacing
                IconButton {
                    visible: sidebar.pinnable
                    icon: "ic_menu_pin"
                    tooltip: sidebar.canvas.translate("Pin Sidebar")
                    selected: sidebar.pinned
                    onClicked: sidebar.pinToggled()
                }
                // an arrow to the side it would move to (user decision; ugui shows a docked-panel glyph)
                IconButton {
                    icon: sidebar.onLeft ? "ic_menu_forward" : "ic_menu_back"
                    tooltip: sidebar.canvas.translate("Move Sidebar")
                    onClicked: sidebar.sideToggled()
                }
                IconButton {
                    visible: sidebar.shownView !== "pages"
                    icon: "ic_menu_search2"
                    tooltip: sidebar.canvas.translate("Search")
                    selected: sidebar.searchOpen
                    onClicked: {
                        sidebar.searchOpen = !sidebar.searchOpen
                        if (sidebar.searchOpen)
                            searchField.forceActiveFocus()
                        else {
                            sidebar.searchQuery = ""
                            searchField.text = ""
                        }
                    }
                }
            }
            IconButton {
                anchors.right: parent.right
                icon: "ic_menu_cancel"
                tooltip: sidebar.canvas.translate("Close")
                onClicked: sidebar.closeClicked()
            }
        }

        // --- section header ---
        Item {
            id: header
            anchors.top: topRow.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: Tokens.sectionHeaderPaddingTop + Tokens.sectionHeaderButtonSize + Tokens.sectionHeaderPaddingBottom

            Text {
                anchors.left: parent.left
                anchors.leftMargin: Tokens.sectionHeaderPaddingStart
                anchors.verticalCenter: addButton.verticalCenter
                text: sidebar.shownView === "outline" ? qsTr("Outline") : sidebar.shownView === "layers" ? qsTr("Layers")
                    : sidebar.shownView === "tabs" ? qsTr("Tabs") : qsTr("Pages")
                color: Tokens.sectionHeaderText
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
            Item {
                id: addButton
                anchors.right: parent.right
                anchors.rightMargin: Tokens.sectionHeaderPaddingEnd
                y: Tokens.sectionHeaderPaddingTop
                width: Tokens.sectionHeaderButtonSize
                height: width
                // Pages: Select in Add's place (a page is added from the canvas), filled while select mode is on
                readonly property bool selecting: sidebar.shownView === "pages" && sidebar.pagesController.active
                readonly property color contentColor: selecting ? Tokens.iconOnSelected : Tokens.sectionHeaderText
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: Tokens.selectedContainer
                    visible: addButton.selecting
                }
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: addButton.contentColor
                    opacity: addMouse.pressed ? Tokens.pressedStateOpacity : addMouse.containsMouse ? Tokens.hoverStateOpacity : 0
                }
                Icon {
                    anchors.centerIn: parent
                    name: sidebar.shownView === "pages" ? "ic_menu_multiselect" : "ic_menu_plus"
                    size: Tokens.sectionHeaderIconSize
                    color: addButton.contentColor
                }
                MouseArea {
                    id: addMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        if (sidebar.shownView === "outline")
                            sidebar.addOutlineEntry()
                        else if (sidebar.shownView === "layers")
                            sidebar.canvas.addLayer()
                        else if (sidebar.shownView === "tabs")
                            sidebar.libraryRequested()
                        else if (sidebar.pagesController.active)
                            sidebar.pagesController.exit()
                        else
                            sidebar.pagesController.enter()
                    }
                }
            }
        }

        // --- search: a stadium under the header while the search button is on (not for the pages) ---
        Item {
            id: searchRow
            readonly property bool shown: sidebar.searchOpen && sidebar.shownView !== "pages"
            anchors.top: header.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: shown ? Tokens.searchFieldHeight + Tokens.searchFieldBelow : 0
            visible: shown
            T.TextField {
                id: searchField
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: Tokens.sectionHeaderPaddingStart
                anchors.rightMargin: Tokens.sectionHeaderPaddingEnd
                height: Tokens.searchFieldHeight
                leftPadding: Tokens.searchFieldTextInset
                rightPadding: clearButton.visible ? Tokens.iconButtonSize + Tokens.buttonSpacing : Tokens.searchFieldIconInset
                verticalAlignment: TextInput.AlignVCenter
                color: Tokens.rowText
                selectionColor: Tokens.textSelection
                selectedTextColor: color
                cursorDelegate: TextCaret {}
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.bodyMediumSize
                onTextChanged: sidebar.searchQuery = text.trim()
                background: Rectangle {
                    radius: height / 2
                    color: Tokens.sidebarSearchField
                    border.width: searchField.activeFocus ? 2 : 0
                    border.color: Tokens.fieldOutlineFocused
                }
                Text {
                    x: searchField.leftPadding
                    anchors.verticalCenter: parent.verticalCenter
                    visible: searchField.text === "" && !searchField.preeditText
                    text: sidebar.shownView === "outline" ? qsTr("Search outlines")
                        : sidebar.shownView === "tabs" ? qsTr("Search tabs") : qsTr("Search layers")
                    color: Tokens.rowSubtle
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
                    tooltip: sidebar.canvas.translate("Clear")
                    contentColor: Tokens.rowSubtle
                    onClicked: {
                        searchField.text = ""
                        searchField.forceActiveFocus()
                    }
                }
                Keys.onEscapePressed: { text = ""; sidebar.searchOpen = false }
            }
        }

        // --- the list ---
        ListView {
            id: list
            visible: sidebar.shownView === "outline" || sidebar.shownView === "layers"
            anchors.top: searchRow.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: bottomRow.top
            anchors.bottomMargin: Tokens.sidebarPaddingH
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            interactive: !sidebar.rowDragging
            model: sidebar.shownView === "outline" ? sidebar.shownOutline : sidebar.shownView === "layers" ? sidebar.shownLayers : []
            delegate: sidebar.shownView === "outline" ? outlineRow : layerRow

            // where a dragged outline entry goes when dropped below the last row: the top level
            Rectangle {
                parent: list.contentItem
                z: 3
                visible: sidebar.outlineDropTarget === -1
                x: Tokens.rowPaddingH
                width: list.width - 2 * Tokens.rowPaddingH
                height: Tokens.pageDropBarWidth
                radius: height / 2
                color: Tokens.pageDropBar
                y: list.contentHeight - height / 2
            }
            // where a dragged layer would land: a bar on the edge of the row it takes the place of, on the
            //  side it comes from (TabsView's)
            Rectangle {
                parent: list.contentItem
                z: 3
                visible: sidebar.layerDragSource >= 0 && sidebar.layerDragTarget !== sidebar.layerDragSource
                x: Tokens.rowPaddingH
                width: list.width - 2 * Tokens.rowPaddingH
                height: Tokens.pageDropBarWidth
                radius: height / 2
                color: Tokens.pageDropBar
                y: (sidebar.layerDragTarget + (sidebar.layerDragTarget > sidebar.layerDragSource ? 1 : 0))
                    * (Tokens.rowHeight + Tokens.rowGap) - height / 2
            }
        }

        TabsView {
            visible: sidebar.shownView === "tabs"
            anchors.top: searchRow.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: bottomRow.top
            anchors.bottomMargin: Tokens.sidebarPaddingH
            canvas: sidebar.canvas
            searchQuery: sidebar.searchQuery
            onNavigated: sidebar.navigated()
        }

        PagesView {
            visible: sidebar.shownView === "pages"
            anchors.top: header.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: bottomRow.top
            anchors.bottomMargin: Tokens.sidebarPaddingH
            canvas: sidebar.canvas
            controller: sidebar.pagesController
            active: sidebar.visible && sidebar.shownView === "pages"
            onNavigated: sidebar.navigated()
        }

        Text {
            visible: list.count === 0 && sidebar.shownView === "outline"
            anchors.top: searchRow.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: Tokens.sectionHeaderPaddingStart
            wrapMode: Text.Wrap
            text: sidebar.canvas.outlineLoading ? qsTr("Reading the outline…")
                : sidebar.searchQuery !== "" ? qsTr("No matching entries.") : qsTr("No outline entries yet. + adds one for the current page.")
            color: Tokens.rowSubtle
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyMediumSize
        }
    }

    // --- outline ---
    // Folded entries, kept by the page's uid (stable while pages move) and, across restarts, per document in the
    //  config (sidebarFolds, SumiCanvas::outlineFolds) by the entry's title and its ordinal among equal titles - never
    //  a row or page number.  A fold hides everything deeper below it.
    property var collapsedUids: ({})
    // the same, by page number, for the rows (derived: a move renumbers the pages, the uids follow)
    readonly property var collapsedPages: {
        const folded = {}
        for (const entry of canvas.outline)
            if (collapsedUids[pageUid(entry.page)])
                folded[entry.page] = true
        return folded
    }
    function pageUid(page) {
        return page >= 0 && page < canvas.pages.length ? canvas.pages[page].uid : -1
    }
    // each outline entry's uid and key, over the current outline
    function entryKeys() {
        const seen = {}
        return canvas.outline.map(entry => {
            const ordinal = seen[entry.title] = (seen[entry.title] || 0) + 1
            return { uid: pageUid(entry.page), key: entry.title + "\u0001" + ordinal }
        })
    }
    property string foldsDocument: ""   // the document collapsedUids belongs to
    property var foldsSaved: []         // what the config holds for it
    function syncFolds() {
        const path = canvas.activeDocumentPath()
        const keyed = entryKeys()
        if (path === "" || keyed.length === 0)
            return   // no document, or its outline not listed yet: try again at the next listing
        if (path !== foldsDocument) {
            foldsDocument = path
            foldsSaved = canvas.outlineFolds()
            const folded = {}
            for (const item of keyed)
                if (foldsSaved.indexOf(item.key) >= 0)
                    folded[item.uid] = true
            collapsedUids = folded
            return
        }
        // an entry gone (deleted, or its page) drops out; a renamed or moved one keeps its fold under its new key
        const keys = keyed.filter(item => collapsedUids[item.uid]).map(item => item.key)
        if (JSON.stringify(keys) !== JSON.stringify(foldsSaved)) {
            foldsSaved = keys
            canvas.setOutlineFolds(keys)
        }
    }
    Connections {
        target: sidebar.canvas
        function onListsChanged() { sidebar.syncFolds() }
    }
    onCollapsedUidsChanged: syncFolds()
    // the rows under a folded ancestor, by page.  The list's model stays the unfiltered array and each row
    //  reads its fold from here, so a fold does not reset the model and the rows can animate away.
    readonly property var foldedEntries: {
        const folded = {}
        // a search flattens the list to the matches (the tag tree's way): nothing is folded
        if (searchQuery !== "")
            return folded
        let hideBelow = -1
        for (const entry of canvas.outline) {
            if (hideBelow >= 0 && entry.level > hideBelow) {
                folded[entry.page] = true
                continue
            }
            hideBelow = entry.hasChildren && collapsedPages[entry.page] ? entry.level : -1
        }
        return folded
    }
    readonly property var shownOutline: searchQuery === "" ? canvas.outline
        : canvas.outline.filter(entry => matchesSearch(entry.title))
    readonly property var shownLayers: searchQuery === "" ? canvas.layers
        : canvas.layers.filter(layer => matchesSearch(layerTitle(layer)))
    // the entry the current page is under: the last one starting at or before it
    readonly property int currentEntryPage: {
        let page = -1
        for (const entry of canvas.outline)
            if (entry.page <= canvas.currentPage - 1)
                page = entry.page
        return page
    }
    function toggleFold(page) {
        const folds = Object.assign({}, collapsedUids)
        const uid = pageUid(page)
        if (folds[uid])
            delete folds[uid]
        else
            folds[uid] = true
        collapsedUids = folds
    }
    function addOutlineEntry() {
        const page = canvas.currentPage - 1
        const existing = canvas.outline.find(entry => entry.page === page)
        // one entry per page: on a page that has one, + renames it
        if (existing)
            renameOutline(existing)
        else
            textDialog.ask(qsTr("New Outline Entry"), "", qsTr("Add"), text => canvas.setOutlineTitle(page, text))
    }
    function renameOutline(entry) {
        textDialog.ask(qsTr("Rename"), entry.title, qsTr("Rename"), text => canvas.setOutlineTitle(entry.page, text))
    }

    // the entry a page's entry sits under (-1: top level), from the whole outline
    function outlineParentOf(page) {
        const all = canvas.outline
        const at = all.findIndex(entry => entry.page === page)
        for (let i = at - 1; i >= 0 && at >= 0; --i)
            if (all[i].level < all[at].level)
                return all[i].page
        return -1
    }
    // where dropping the dragged entry at a point of the list's content would put it: the page of the row
    //  under the point, -1 below the last row (top level), -2 nowhere (itself or its own subtree)
    function outlineDropAt(contentY) {
        if (contentY >= list.contentHeight)
            return -1
        const index = list.indexAt(list.width / 2, contentY)
        if (index < 0)
            return -2
        const target = shownOutline[index].page
        const all = canvas.outline
        const at = all.findIndex(entry => entry.page === outlineDragSource)
        if (at < 0 || target === outlineDragSource)
            return -2
        for (let i = at + 1; i < all.length && all[i].level > all[at].level; ++i)
            if (all[i].page === target)
                return -2
        return target
    }
    function finishOutlineDrag() {
        const source = outlineDragSource
        const target = outlineDropTarget
        outlineDragSource = -1
        outlineDropTarget = -2
        if (source < 0 || target === -2)
            return
        // dropped on its own parent takes it back out of that parent (OUTLINE_OUTDENT)
        const parentPage = target >= 0 && target === outlineParentOf(source) ? -2 : target
        // the folds follow their pages; only the new parent opens, so the entry dropped on it does not vanish
        if (target === -1 ? canvas.outlineToTopLevel(source) : canvas.nestOutline(source, parentPage)) {
            const folds = Object.assign({}, collapsedUids)
            delete folds[pageUid(target)]
            collapsedUids = folds
        }
    }

    Component {
        id: outlineRow
        Item {
            id: outlineSlot
            required property var modelData
            width: ListView.view.width
            height: entryRow.implicitHeight
            // the dragged row is drawn over its neighbours
            z: outlineDrag.active ? 2 : 0
            opacity: outlineDrag.active ? Tokens.pageDragGhostOpacity : 1

            // the row it would nest under
            Rectangle {
                visible: sidebar.outlineDropTarget === outlineSlot.modelData.page
                x: outlineSlot.modelData.level * Tokens.rowIndent
                y: Tokens.rowGap / 2
                width: parent.width - x
                height: Tokens.rowHeight
                radius: height / 2
                color: Tokens.rowDropTarget
            }

            SidebarRow {
                id: entryRow
                width: outlineSlot.width
                label: outlineSlot.modelData.title
                subtleText: outlineSlot.modelData.page + 1
                level: outlineSlot.modelData.level
                selected: outlineSlot.modelData.page === sidebar.currentEntryPage
                hasChildren: outlineSlot.modelData.hasChildren && sidebar.searchQuery === ""
                expanded: !sidebar.collapsedPages[outlineSlot.modelData.page]
                folded: !!sidebar.foldedEntries[outlineSlot.modelData.page]
                extras: [{ icon: "ic_menu_overflow", onClicked: () => entryRow.openMenu(width - Tokens.rowHeight, height) }]
                function openMenu(pointX, pointY) {
                    outlineMenu.entry = outlineSlot.modelData
                    outlineMenu.openAt(entryRow, pointX, pointY)
                }
                onClicked: {
                    sidebar.canvas.jumpToPage(outlineSlot.modelData.page)
                    sidebar.navigated()
                }
                onChevronClicked: sidebar.toggleFold(outlineSlot.modelData.page)
                onMenuRequested: (pointX, pointY) => entryRow.openMenu(pointX, pointY)

                // y only; a drag steals the press from the row's own mouse area, so it is no click
                DragHandler {
                    id: outlineDrag
                    xAxis.enabled: false
                    yAxis.minimum: -outlineSlot.y
                    // the row may go to the list's end (its top at the content's bottom): that is the top level drop
                    yAxis.maximum: outlineSlot.ListView.view.contentHeight - outlineSlot.y
                    onActiveChanged: {
                        if (active) {
                            sidebar.outlineDragSource = outlineSlot.modelData.page
                            sidebar.outlineDropTarget = -2
                        } else {
                            entryRow.y = 0
                            sidebar.finishOutlineDrag()
                        }
                    }
                }
                onYChanged: {
                    if (outlineDrag.active)
                        sidebar.outlineDropTarget = sidebar.outlineDropAt(outlineSlot.y + y + Tokens.rowHeight / 2)
                }
            }
        }
    }

    MenuPopup {
        id: outlineMenu
        canvas: sidebar.canvas
        property var entry: null
        // indenting nests the entry under the previous entry on its level (the drag-onto-a-row of the
        //  ugui sidebar, without the drag); none when it is the first child of its parent
        readonly property int indentParent: {
            if (!entry)
                return -1
            const all = sidebar.canvas.outline
            for (let i = all.findIndex(other => other.page === entry.page) - 1; i >= 0; --i) {
                if (all[i].level === entry.level)
                    return all[i].page
                if (all[i].level < entry.level)
                    return -1
            }
            return -1
        }
        groups: entry ? [[
            { text: qsTr("Rename"), icon: "ic_menu_editbox", onTriggered: () => sidebar.renameOutline(outlineMenu.entry) },
            { text: qsTr("Indent"), icon: "chevron_right", enabled: outlineMenu.indentParent >= 0,
              onTriggered: () => sidebar.canvas.nestOutline(outlineMenu.entry.page, outlineMenu.indentParent) },
            { text: qsTr("Outdent"), icon: "chevron_left", enabled: outlineMenu.entry.level > 0,
              onTriggered: () => sidebar.canvas.nestOutline(outlineMenu.entry.page, -2) },
            { text: qsTr("Move to Top Level"), icon: "arrow_up", enabled: outlineMenu.entry.level > 1,
              onTriggered: () => sidebar.canvas.outlineToTopLevel(outlineMenu.entry.page) }
        ], [
            { text: qsTr("Delete Entry"), icon: "ic_menu_discard", danger: true,
              onTriggered: () => sidebar.canvas.removeOutlineEntry(outlineMenu.entry.page) }
        ]] : []
    }

    // --- layers ---
    function layerTitle(layer) { return layer.name !== "" ? layer.name : qsTr("Layer") }

    Component {
        id: layerRow
        Item {
            id: layerSlot
            required property var modelData
            required property int index
            width: ListView.view.width
            height: Tokens.rowHeight + Tokens.rowGap
            z: layerDrag.active ? 2 : 0

            SidebarRow {
                id: layerRowItem
                width: layerSlot.width
                label: sidebar.layerTitle(layerSlot.modelData)
                selected: layerSlot.modelData.id === sidebar.canvas.currentLayer
                dimmed: layerSlot.modelData.hidden
                opacity: layerDrag.active ? Tokens.pageDragGhostOpacity : 1
                // lock and visibility show while they are not the default, and on hover
                extras: [
                    { icon: layerSlot.modelData.hidden ? "ic_menu_hidden" : "ic_menu_visible", shown: layerSlot.modelData.hidden,
                      onClicked: () => sidebar.canvas.setLayerHidden(layerSlot.modelData.id, !layerSlot.modelData.hidden) },
                    { icon: layerSlot.modelData.locked ? "ic_menu_lock" : "ic_menu_unlock", shown: layerSlot.modelData.locked,
                      onClicked: () => sidebar.canvas.setLayerLocked(layerSlot.modelData.id, !layerSlot.modelData.locked) },
                    { icon: "ic_menu_overflow", onClicked: () => layerRowItem.openMenu(width - Tokens.rowHeight, height) }
                ]
                function openMenu(pointX, pointY) {
                    layerMenu.layer = layerSlot.modelData
                    layerMenu.openAt(layerRowItem, pointX, pointY)
                }
                onClicked: sidebar.canvas.setCurrentLayer(layerSlot.modelData.id)
                onMenuRequested: (pointX, pointY) => layerRowItem.openMenu(pointX, pointY)

                // y only; a drag steals the press from the row's own mouse area, so it is no click
                DragHandler {
                    id: layerDrag
                    xAxis.enabled: false
                    yAxis.minimum: -layerSlot.y
                    yAxis.maximum: layerSlot.ListView.view.contentHeight - layerSlot.y - Tokens.rowHeight
                    onActiveChanged: {
                        if (active) {
                            sidebar.layerDragSource = layerSlot.index
                            sidebar.layerDragTarget = layerSlot.index
                        } else {
                            const source = sidebar.layerDragSource
                            const target = sidebar.layerDragTarget
                            sidebar.layerDragSource = -1
                            sidebar.layerDragTarget = -1
                            layerRowItem.y = 0
                            // the layer takes the target row's place in the stack (table indices, not rows)
                            if (source >= 0 && target >= 0 && target !== source)
                                sidebar.canvas.moveLayer(sidebar.shownLayers[source].zIndex, sidebar.shownLayers[target].zIndex)
                        }
                    }
                }
                onYChanged: {
                    if (layerDrag.active)
                        sidebar.layerDragTarget = Math.max(0, Math.min(sidebar.shownLayers.length - 1,
                            Math.round((layerSlot.y + y) / (Tokens.rowHeight + Tokens.rowGap))))
                }
            }
        }
    }

    MenuPopup {
        id: layerMenu
        canvas: sidebar.canvas
        property var layer: null
        readonly property int layerCount: sidebar.canvas.layers.length
        groups: layer ? [[
            { text: qsTr("Rename"), icon: "ic_menu_editbox",
              onTriggered: () => sidebar.textDialog.ask(qsTr("Rename Layer"), sidebar.layerTitle(layerMenu.layer),
                  qsTr("Rename"), text => sidebar.canvas.renameLayer(layerMenu.layer.id, text)) },
            { text: layerMenu.layer.locked ? qsTr("Unlock") : qsTr("Lock"),
              icon: layerMenu.layer.locked ? "ic_menu_unlock" : "ic_menu_lock",
              onTriggered: () => sidebar.canvas.setLayerLocked(layerMenu.layer.id, !layerMenu.layer.locked) },
            { text: layerMenu.layer.hidden ? qsTr("Show") : qsTr("Hide"),
              icon: layerMenu.layer.hidden ? "ic_menu_visible" : "ic_menu_hidden",
              onTriggered: () => sidebar.canvas.setLayerHidden(layerMenu.layer.id, !layerMenu.layer.hidden) }
        ], [
            { text: qsTr("Move Up"), icon: "arrow_up", enabled: layerMenu.layer.zIndex < layerMenu.layerCount - 1,
              onTriggered: () => sidebar.canvas.moveLayer(layerMenu.layer.zIndex, layerMenu.layer.zIndex + 1) },
            { text: qsTr("Move Down"), icon: "arrow_down", enabled: layerMenu.layer.zIndex > 0,
              onTriggered: () => sidebar.canvas.moveLayer(layerMenu.layer.zIndex, layerMenu.layer.zIndex - 1) }
        ], [
            { text: qsTr("Delete Layer"), icon: "ic_menu_discard", danger: true, enabled: layerMenu.layerCount > 1,
              onTriggered: () => sidebar.canvas.removeLayer(layerMenu.layer.id) }
        ]] : []
    }

    // one segment of the view switcher: joined like the tabs, the active one a full pill
    component ViewSegment: Item {
        id: segment
        property string text: ""
        property string icon: ""
        property bool active: false
        property bool joinLeft: false
        property bool joinRight: false
        signal clicked()
        height: Tokens.viewSwitchHeight

        readonly property real full: height / 2
        property real leftRadius: active || !joinLeft ? full : Tokens.innerCorner
        property real rightRadius: active || !joinRight ? full : Tokens.innerCorner
        Behavior on leftRadius { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
        Behavior on rightRadius { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
        readonly property color contentColor: active ? Tokens.textOnActiveTab : Tokens.tabText

        Rectangle {
            anchors.fill: parent
            topLeftRadius: segment.leftRadius
            bottomLeftRadius: segment.leftRadius
            topRightRadius: segment.rightRadius
            bottomRightRadius: segment.rightRadius
            color: segment.active ? Tokens.activeTabContainer : Tokens.tabContainer
            Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
        }
        Rectangle {
            anchors.fill: parent
            topLeftRadius: segment.leftRadius
            bottomLeftRadius: segment.leftRadius
            topRightRadius: segment.rightRadius
            bottomRightRadius: segment.rightRadius
            color: segment.contentColor
            opacity: mouse.pressed ? Tokens.pressedStateOpacity : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Row {
            anchors.centerIn: parent
            spacing: Tokens.rowIconGap
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: segment.icon
                size: Tokens.rowIconSize
                color: segment.contentColor
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: segment.width > Tokens.iconButtonSize + Tokens.rowIconSize
                text: segment.text
                color: segment.contentColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: segment.clicked()
        }
    }
}

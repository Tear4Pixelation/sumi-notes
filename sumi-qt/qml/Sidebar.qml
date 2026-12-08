import QtQuick
import QtQuick.Effects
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
Item {
    id: sidebar

    required property SumiCanvas canvas
    required property TextDialog textDialog
    // the Pages view's select mode and actions, shared by the pinned and the floating sidebar
    required property PagesController pagesController
    property bool pinned: true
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
        anchors.topMargin: sidebar.pinned ? Tokens.sidebarPaddingTop : Tokens.sidebarPaddingH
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
                    icon: "ic_menu_pin"
                    selected: sidebar.pinned
                    onClicked: sidebar.pinToggled()
                }
                // names the side it would move to (as the ugui sidebar's side toggle)
                IconButton {
                    icon: sidebar.onLeft ? "ic_menu_sidebar_right" : "ic_menu_sidebar_left"
                    onClicked: sidebar.sideToggled()
                }
            }
            IconButton {
                anchors.right: parent.right
                icon: "ic_menu_cancel"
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

        // --- the list ---
        ListView {
            id: list
            visible: sidebar.shownView === "outline" || sidebar.shownView === "layers"
            anchors.top: header.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: bottomRow.top
            anchors.bottomMargin: Tokens.sidebarPaddingH
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: sidebar.shownView === "outline" ? sidebar.canvas.outline : sidebar.shownView === "layers" ? sidebar.canvas.layers : []
            delegate: sidebar.shownView === "outline" ? outlineRow : layerRow
        }

        TabsView {
            visible: sidebar.shownView === "tabs"
            anchors.top: header.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: bottomRow.top
            anchors.bottomMargin: Tokens.sidebarPaddingH
            canvas: sidebar.canvas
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
            anchors.top: header.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: Tokens.sectionHeaderPaddingStart
            wrapMode: Text.Wrap
            text: qsTr("No outline entries yet. + adds one for the current page.")
            color: Tokens.rowSubtle
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyMediumSize
        }
    }

    // --- outline ---
    // folded entries by page number, as the ugui sidebar keeps them; a fold hides everything deeper below it
    property var collapsedPages: ({})
    // the rows under a folded ancestor, by page.  The list's model stays the unfiltered array and each row
    //  reads its fold from here, so a fold does not reset the model and the rows can animate away.
    readonly property var foldedEntries: {
        const folded = {}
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
    // the entry the current page is under: the last one starting at or before it
    readonly property int currentEntryPage: {
        let page = -1
        for (const entry of canvas.outline)
            if (entry.page <= canvas.currentPage - 1)
                page = entry.page
        return page
    }
    function toggleFold(page) {
        const folds = Object.assign({}, collapsedPages)
        if (folds[page])
            delete folds[page]
        else
            folds[page] = true
        collapsedPages = folds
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

    Component {
        id: outlineRow
        SidebarRow {
            id: entryRow
            required property var modelData
            width: ListView.view.width
            label: modelData.title
            subtleText: modelData.page + 1
            level: modelData.level
            selected: modelData.page === sidebar.currentEntryPage
            hasChildren: modelData.hasChildren
            expanded: !sidebar.collapsedPages[modelData.page]
            folded: !!sidebar.foldedEntries[modelData.page]
            extras: [{ icon: "ic_menu_overflow", onClicked: () => openMenu(width - Tokens.rowHeight, height) }]
            function openMenu(pointX, pointY) {
                outlineMenu.entry = modelData
                outlineMenu.openAt(entryRow, pointX, pointY)
            }
            onClicked: {
                sidebar.canvas.jumpToPage(modelData.page)
                sidebar.navigated()
            }
            onChevronClicked: sidebar.toggleFold(modelData.page)
            onMenuRequested: (pointX, pointY) => openMenu(pointX, pointY)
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
        SidebarRow {
            id: layerRowItem
            required property var modelData
            width: ListView.view.width
            label: sidebar.layerTitle(modelData)
            selected: modelData.id === sidebar.canvas.currentLayer
            dimmed: modelData.hidden
            // lock and visibility show while they are not the default, and on hover
            extras: [
                { icon: modelData.hidden ? "ic_menu_hidden" : "ic_menu_visible", shown: modelData.hidden,
                  onClicked: () => sidebar.canvas.setLayerHidden(modelData.id, !modelData.hidden) },
                { icon: modelData.locked ? "ic_menu_lock" : "ic_menu_unlock", shown: modelData.locked,
                  onClicked: () => sidebar.canvas.setLayerLocked(modelData.id, !modelData.locked) },
                { icon: "ic_menu_overflow", onClicked: () => openMenu(width - Tokens.rowHeight, height) }
            ]
            function openMenu(pointX, pointY) {
                layerMenu.layer = modelData
                layerMenu.openAt(layerRowItem, pointX, pointY)
            }
            onClicked: sidebar.canvas.setCurrentLayer(modelData.id)
            onMenuRequested: (pointX, pointY) => openMenu(pointX, pointY)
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

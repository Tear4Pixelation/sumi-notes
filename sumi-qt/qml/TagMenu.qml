import QtQuick
import QtQuick.Templates as T
import Sumi

// The tag menu: a menu with search, on the model of Hiki's /embed menu (LinkPropertyPicker in
//  editor/InlineFormulaPopovers.kt): the search field as a stadium segment of its own above one group holding the label (MenuSearchField,
//  Hiki's LinkSearchField) and a short list that scrolls (tagMenuVisibleRows), at the menu's max width, on
//  MenuSurface like every menu.  With no query the list is the library's tag tree, indented; typing filters
//  it to the tags whose name contains the text (exact first, then those starting with it), and offers
//  "Create tag “…”" first while no tag has that name.  Tags are Hiki's checkbox items: a click ticks or
//  unticks and the menu stays open.  Up/Down move the highlight, Enter takes the highlighted row (the
//  create row while a query has no exact match, as the ugui popup's Enter) and clears the field; the menu stays
//  open and the field keeps focus, Escape or a tap outside closes.
// Used for a notebook's tags (Create Notebook, a card's Tags…) and the editor's tag button (PageTagMenu):
//  - `choices` ([{text, icon}]) puts a first step before the tags (This Page / Whole Notebook), `chosen`
//    says which; the owner then calls showTags().
//  - a second group under the first (`todoOffered`, `doneText`) for the page's Add it as a to-do and Done.
// checkedIds is the ticked set; the menu changes it on a tick and says so with `toggled`.
T.Popup {
    id: menu

    required property SumiCanvas canvas
    property string label: ""
    property string choiceLabel: ""    // the label while `choices` shows
    property var choices: []
    property bool choosing: false
    property var checkedIds: []
    property bool todoOffered: false
    property bool todoChecked: false
    property string doneText: ""
    signal chosen(int index)
    signal toggled(string tagId, bool checked)
    signal done()

    property var tags: []            // [{id, depth, name}], the tree depth first (SumiCanvas.tagTree)
    property string query: searchField.text
    property int highlighted: 0

    function reload() { tags = canvas.tagTree() }
    // after a choice: the tags step, with its label and what is ticked to start with
    function showTags(newLabel, ids) {
        label = newLabel
        checkedIds = (ids || []).slice()
        searchField.text = ""
        highlighted = 0
        choosing = false
        searchField.forceActiveFocus()
    }

    property real anchorX: 0
    property real anchorY: 0
    property bool alignRight: false
    property bool alignBottom: false   // anchorY is the menu's bottom (openAbove)
    // below an item, its left edge on the item's (its right with alignRight)
    function openBelow(item, alignRightEdge, gap) {
        const corner = item.mapToItem(parent, alignRightEdge ? item.width : 0, item.height)
        anchorX = corner.x
        anchorY = corner.y + (gap === undefined ? Tokens.menuOffset : gap)
        alignRight = !!alignRightEdge
        alignBottom = false
        open()
    }
    // above an item (a button of a bar at the window's bottom), its right edge on the item's with alignRight
    function openAbove(item, alignRightEdge) {
        const corner = item.mapToItem(parent, alignRightEdge ? item.width : 0, 0)
        anchorX = corner.x
        anchorY = corner.y - Tokens.menuOffset
        alignRight = !!alignRightEdge
        alignBottom = true
        open()
    }
    // at a point of an item (a menu item's place, a right click)
    function openAt(item, pointX, pointY) {
        const point = item.mapToItem(parent, pointX, pointY)
        anchorX = point.x
        anchorY = point.y
        alignRight = false
        alignBottom = false
        open()
    }

    parent: T.Overlay.overlay
    padding: 0
    margins: Tokens.menuOffset
    // modal without a dim, like MenuPopup: the closing press is used up
    modal: true
    dim: false
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    background: null
    // a template Popup has no implicit size of its own (a style gives it one)
    implicitWidth: contentItem.implicitWidth
    implicitHeight: contentItem.implicitHeight
    // clamped with the implicit size: a Popup squeezed by its margins reports the squeezed height, which
    //  would never move it up (it ran off the window's bottom)
    x: Math.max(Tokens.menuOffset, Math.min(alignRight ? anchorX - implicitWidth : anchorX,
        (parent ? parent.width : 0) - implicitWidth - Tokens.menuOffset))
    y: Math.max(Tokens.menuOffset, Math.min(alignBottom ? anchorY - implicitHeight : anchorY,
        (parent ? parent.height : 0) - implicitHeight - Tokens.menuOffset))

    Shortcut {
        sequence: "Escape"
        enabled: menu.visible
        onActivated: menu.close()
    }

    onAboutToShow: {
        reload()
        searchField.text = ""
        highlighted = 0
        choosing = choices.length > 0
    }
    onOpened: if (!choosing) searchField.forceActiveFocus()
    onQueryChanged: highlighted = 0

    readonly property string trimmedQuery: query.trim()
    readonly property var rows: {
        if (choosing)
            return choices.map((choice, index) => ({ kind: "choice", text: choice.text, icon: choice.icon || "", index: index }))
        const wanted = trimmedQuery.toLowerCase()
        if (wanted === "") {
            if (tags.length === 0)
                return [{ kind: "hint", text: qsTr("No tags yet. Type a name to create one.") }]
            return tags.map(tag => ({ kind: "tag", id: tag.id, text: tag.name, depth: tag.depth }))
        }
        const rank = tag => {
            const name = tag.name.toLowerCase()
            return name === wanted ? 0 : name.startsWith(wanted) ? 1 : 2
        }
        const matches = tags.filter(tag => tag.name.toLowerCase().includes(wanted))
            .sort((first, second) => rank(first) - rank(second) || first.name.localeCompare(second.name))
            .map(tag => ({ kind: "tag", id: tag.id, text: tag.name, depth: 0 }))
        const exact = matches.length > 0 && matches[0].text.toLowerCase() === wanted
        return exact ? matches : [{ kind: "create", text: qsTr("Create tag “%1”").arg(trimmedQuery) }].concat(matches)
    }

    function toggle(tagId) {
        const wasChecked = checkedIds.includes(tagId)
        checkedIds = wasChecked ? checkedIds.filter(id => id !== tagId) : checkedIds.concat([tagId])
        toggled(tagId, !wasChecked)
    }
    // the query as a tag (TagMenu::State::createFromQuery): the existing one of that name, else a new one
    //  at the top level; ticked either way, and the query cleared
    function createFromQuery() {
        const name = trimmedQuery
        if (name === "")
            return
        const existing = tags.find(tag => tag.name.toLowerCase() === name.toLowerCase())
        let tagId = existing ? existing.id : canvas.addTag(name, "")
        if (!existing)
            reload()
        if (tagId !== "" && !checkedIds.includes(tagId))
            toggle(tagId)
        searchField.text = ""
    }
    function activate(row, fromKeyboard) {
        if (!row)
            return
        if (row.kind === "choice")
            chosen(row.index)
        else if (row.kind === "create")
            createFromQuery()
        else if (row.kind === "tag") {
            toggle(row.id)
            // Enter takes the query as answered; a click keeps it for the next tick
            if (fromKeyboard)
                searchField.text = ""
        }
    }
    function moveHighlight(step) {
        if (rows.length === 0)
            return
        highlighted = (highlighted + step + rows.length) % rows.length
        list.positionViewAtIndex(highlighted, ListView.Contain)
    }

    readonly property bool footerShown: !choosing && (todoOffered || doneText !== "")

    contentItem: Column {
        spacing: Tokens.menuGroupGap

        // the search field, a segment of its own (Hiki's field segment): a stadium, the group gap below it
        Item {
            visible: !menu.choosing
            width: Tokens.tagMenuWidth
            height: Tokens.menuSearchFieldHeight
            MenuSurface {
                anchors.fill: parent
                color: Tokens.menuSearchContainer
                topLeftRadius: height / 2
                topRightRadius: height / 2
                bottomLeftRadius: height / 2
                bottomRightRadius: height / 2
            }
            MenuSearchField {
                id: searchField
                anchors.fill: parent
                placeholderText: qsTr("Find or create a tag")
                onMoveHighlight: step => menu.moveHighlight(step)
                // Enter adds the highlighted row (or creates the typed tag), clears the field and keeps the menu open
                //  with the field focused, so several tags can be added in a row; Escape or a tap outside closes
                onConfirmed: {
                    menu.activate(menu.rows[menu.highlighted], true)
                    searchField.forceActiveFocus()
                }
            }
        }

        // the group: its label (the step's title heads the results), the list
        Item {
            width: Tokens.tagMenuWidth
            height: groupColumn.implicitHeight + 2 * Tokens.menuGroupPadding
            MenuSurface {
                anchors.fill: parent
                first: menu.choosing
                last: !menu.footerShown
            }
            Column {
                id: groupColumn
                x: Tokens.menuGroupPadding
                y: Tokens.menuGroupPadding
                width: parent.width - 2 * Tokens.menuGroupPadding
                spacing: Tokens.menuItemGap

                Text {
                    readonly property string shownLabel: menu.choosing ? menu.choiceLabel : menu.label
                    visible: shownLabel !== ""
                    width: parent.width
                    height: Tokens.menuGroupLabelHeight
                    leftPadding: Tokens.menuItemPaddingH
                    rightPadding: Tokens.menuItemPaddingH
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: shownLabel
                    color: Tokens.menuIcon
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.labelLargeSize
                    font.weight: Tokens.labelLargeWeight
                }


                ListView {
                    id: list
                    width: parent.width
                    readonly property int shownRows: Math.min(menu.rows.length, Tokens.tagMenuVisibleRows)
                    height: shownRows * Tokens.menuItemHeight + Math.max(0, shownRows - 1) * Tokens.menuItemGap
                    model: menu.rows
                    spacing: Tokens.menuItemGap
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: MenuCheckRow {
                        required property var modelData
                        required property int index
                        width: list.width
                        text: modelData.text
                        icon: modelData.kind === "create" ? "ic_menu_plus" : modelData.icon || ""
                        checkable: modelData.kind === "tag"
                        checked: modelData.kind === "tag" && menu.checkedIds.includes(modelData.id)
                        indent: (modelData.depth || 0) * Tokens.tagMenuIndent
                        enabled: modelData.kind !== "hint"
                        highlighted: index === menu.highlighted && modelData.kind !== "hint"
                        menuBottom: index === menu.rows.length - 1 && !menu.footerShown
                        onClicked: menu.activate(modelData, false)
                    }

                    T.ScrollBar.vertical: T.ScrollBar {
                        id: scrollBar
                        parent: list
                        anchors.top: list.top
                        anchors.bottom: list.bottom
                        anchors.right: list.right
                        width: Tokens.menuScrollbarHitWidth
                        // only while the list overflows (a template scroll bar shows whatever its policy)
                        visible: list.visibleArea.heightRatio < 0.999
                        policy: T.ScrollBar.AlwaysOn
                        minimumSize: list.height > 0 ? Tokens.menuScrollbarMinLength / list.height : 0
                        contentItem: Item {
                            implicitWidth: Tokens.menuScrollbarHitWidth
                            Rectangle {
                                anchors.right: parent.right
                                anchors.rightMargin: (Tokens.menuScrollbarHitWidth - Tokens.menuScrollbarHoverWidth) / 2
                                height: parent.height
                                width: scrollBar.hovered || scrollBar.pressed ? Tokens.menuScrollbarHoverWidth : Tokens.menuScrollbarWidth
                                radius: width / 2
                                color: Tokens.menuScrollbarThumb
                                opacity: scrollBar.pressed ? Tokens.menuScrollbarPressedOpacity
                                    : scrollBar.hovered ? Tokens.menuScrollbarHoverOpacity : Tokens.menuScrollbarOpacity
                                Behavior on width { NumberAnimation { duration: Tokens.effectsDuration } }
                            }
                        }
                    }
                }
            }
        }

        // the page's to-do choice and Done (PageTagMenu)
        Item {
            visible: menu.footerShown
            width: Tokens.tagMenuWidth
            height: visible ? footerColumn.implicitHeight + 2 * Tokens.menuGroupPadding : 0
            MenuSurface {
                anchors.fill: parent
                first: false
            }
            Column {
                id: footerColumn
                x: Tokens.menuGroupPadding
                y: Tokens.menuGroupPadding
                width: parent.width - 2 * Tokens.menuGroupPadding
                spacing: Tokens.menuItemGap
                MenuCheckRow {
                    visible: menu.todoOffered
                    width: parent.width
                    text: qsTr("Add it as a to-do")
                    checkable: true
                    checked: menu.todoChecked
                    menuBottom: menu.doneText === ""
                    onClicked: menu.todoChecked = !menu.todoChecked
                }
                MenuCheckRow {
                    visible: menu.doneText !== ""
                    width: parent.width
                    text: menu.doneText
                    icon: "check"
                    menuBottom: true
                    onClicked: menu.done()
                }
            }
        }
    }
}

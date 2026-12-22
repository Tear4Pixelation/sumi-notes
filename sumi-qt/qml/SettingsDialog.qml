import QtQuick
import QtQuick.Templates as T
import Sumi
import "SettingsCatalog.js" as Catalog

// Settings (Hiki's Settings dialog, hiki/docs/ui-settings.md; docs/agent/qt-spike.md "Settings"): the
//  Preferences dialog's prefs, laid out by SettingsCatalog.js.  A dialog on a wide window (the window less
//  80, up to 1120 x 840), full screen below 840.  Left the categories as a connected list under a search
//  field, right the open page in a rounded pane; below 760 wide they take turns, the page with a back arrow.
// Every change applies at once and is saved, as the ugui tool popups do: there is no OK.
// Search: every word must be in a setting's title, description, choices or aliases, or its page's label or
//  aliases (accents and case ignored), with at least one in the setting's own texts.  The categories filter to those with matches, each listing up to 5
//  matching settings; the page stays if it has matches, else the first matching page opens; matching rows
//  are tinted.  Choosing a result opens its page and scrolls the row to the middle with a pulse.
T.Popup {
    id: dialog

    required property SumiCanvas canvas
    required property TextDialog textDialog
    required property ConfirmDialog confirmDialog

    parent: T.Overlay.overlay
    readonly property real windowWidth: parent ? parent.width : 0
    readonly property real windowHeight: parent ? parent.height : 0
    readonly property bool wide: windowWidth >= Tokens.settingsWideWindow
    width: wide ? Math.min(windowWidth - Tokens.settingsWindowInset, Tokens.settingsMaxWidth) : windowWidth
    height: wide ? Math.min(windowHeight - Tokens.settingsWindowInset, Tokens.settingsMaxHeight) : windowHeight
    x: (windowWidth - width) / 2
    y: (windowHeight - height) / 2
    padding: 0
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    background: Rectangle {
        radius: dialog.wide ? Tokens.dialogCorner : 0
        color: Tokens.settingsContainer
    }

    // --- the model: pages of sections of rows, built when the dialog opens ---
    // row: {key, kind ("pref", "action", "info"), pref (the core's), title, description, haystack, pageId}
    property var pages: []
    property string currentPageId: "general"
    readonly property var currentPage: pages.find(page => page.id === currentPageId) || null
    property int revision: 0          // a pref was written: every row reads its value again
    property bool pageShown: false    // narrow: the page instead of the list
    readonly property bool split: width >= Tokens.settingsSplitWidth

    // pageId: open on that page (SettingsCatalog's ids), as the pen's "Pen settings…" does
    function openSettings(pageId) {
        buildPages()
        searchField.text = ""
        pageShown = !!pageId
        if (pageId)
            currentPageId = pageId
        open()
        // as the ugui openPreferences(): say so when nothing set here can be saved (disableConfigSave)
        canvas.preferencesOpened()
    }

    Connections {
        target: dialog.canvas
        function onPrefsChanged() { dialog.revision++ }
    }

    property var prefInfo: ({})  // name -> the core's pref, for the rows a row depends on
    function buildPages() {
        const prefs = {}
        for (const pref of canvas.preferences())
            prefs[pref.name] = pref
        prefInfo = prefs
        const placed = {}
        const built = []
        for (const category of Catalog.categories) {
            const pageHaystack = Catalog.normalize(category.label + " " + category.keywords)
            const page = { id: category.id, label: category.label, icon: category.icon,
                navGroup: category.navGroup, subtitle: category.subtitle, haystack: pageHaystack, sections: [] }
            for (const section of category.sections) {
                const rows = []
                for (const key of section.settings) {
                    const row = makeRow(key, prefs[key], page)
                    if (row) {
                        rows.push(row)
                        placed[key] = true
                    }
                }
                if (rows.length > 0)
                    page.sections.push({ title: section.title, rows: rows })
            }
            built.push(page)
        }
        // a pref the catalog does not know: on its group's page, under Other
        for (const name in prefs) {
            if (placed[name] || Catalog.hidden.indexOf(name) >= 0 || prefs[name].type === "button"
                    || prefs[name].type === "label")
                continue
            const page = built.find(candidate => candidate.id === Catalog.categoryOfGroup[prefs[name].group])
                || built.find(candidate => candidate.id === "advanced")
            let other = page.sections.find(section => section.title === qsTr("Other"))
            if (!other) {
                other = { title: qsTr("Other"), rows: [] }
                page.sections.push(other)
            }
            other.rows.push(makeRow(name, prefs[name], page))
        }
        pages = built.filter(page => page.sections.length > 0)
        if (!pages.some(page => page.id === currentPageId) && pages.length > 0)
            currentPageId = pages[0].id
    }

    function makeRow(key, pref, page) {
        const info = Catalog.settings[key] || {}
        const kind = info.kind || "pref"
        if (kind === "pref" && !pref)
            return null  // another platform's
        // a composite stands for several keys: a pref of its own making, so the row picks its control as for a
        //  pref (a switch, a button group, a menu); its value comes from the catalog's read()
        if (kind === "composite") {
            if (info.needsPref && !prefInfo[info.needsPref])
                return null  // the keys it stands for are another platform's
            pref = { name: key, type: info.control === "switch" ? "bool" : "int", choices: info.choices || null }
        }
        if (pref && pref.choices && info.omitChoices) {
            pref = Object.assign({}, pref)
            pref.choices = pref.choices.filter(choice => info.omitChoices.indexOf(Number(choice.value)) < 0)
        }
        const title = info.title || (pref ? pref.title : key)
        const description = key === "aboutVersion" ? canvas.buildInfo() : (info.description || (pref ? pref.description : ""))
        const choices = pref && pref.choices ? pref.choices.map(choice => choice.label).join(" ") : ""
        // a dependency another platform does not have is no dependency
        const requires = (info.requires || []).filter(name => !!prefInfo[name])
        return { key: key, kind: kind, pref: pref || null, title: title, description: description,
            danger: !!info.danger, pageId: page.id, requires: requires, valueAlias: info.valueAlias || null,
            composite: kind === "composite" ? info : null,
            haystack: Catalog.normalize([title, description, choices, info.keywords || ""].join(" ")) }
    }

    // --- search ---
    readonly property var words: Catalog.queryWords(searchField.text)
    readonly property bool searching: words.length > 0
    // [{page, rows}] in page order, the pages with a matching row
    readonly property var results: {
        if (!searching)
            return []
        const found = []
        for (const page of pages) {
            const rows = []
            for (const section of page.sections) {
                for (const row of section.rows) {
                    // the words may be split between the page and the row ("shapes radius"), but one at
                    //  least must be the row's own, or a page alias would light every row of the page
                    if (Catalog.matchesAll(words, row.haystack + " " + page.haystack)
                            && Catalog.matchesAny(words, row.haystack))
                        rows.push(row)
                }
            }
            if (rows.length > 0 || Catalog.matchesAll(words, page.haystack))
                found.push({ page: page, rows: rows })
        }
        return found
    }
    readonly property var matchedKeys: {
        const keys = {}
        for (const result of results)
            for (const row of result.rows)
                keys[row.key] = true
        return keys
    }
    // the open page stays while it has matches, else the first page with one opens
    onResultsChanged: {
        if (results.length > 0 && !results.some(result => result.page.id === currentPageId))
            currentPageId = results[0].page.id
    }

    function showPage(pageId) {
        currentPageId = pageId
        pageShown = true
        pageFlick.contentY = 0
    }

    // the row's page opens, the row scrolls to the middle and pulses
    property var rowItems: ({})
    function showRow(row) {
        showPage(row.pageId)
        Qt.callLater(() => {
            const item = rowItems[row.key]
            if (!item)
                return
            const rowY = item.mapToItem(pageFlick.contentItem, 0, 0).y
            const target = rowY - (pageFlick.height - item.height) / 2
            pageFlick.contentY = Math.max(0, Math.min(target, pageFlick.contentHeight - pageFlick.height))
            item.pulse()
        })
    }

    function activateFirstResult() {
        if (results.length === 0)
            return
        if (results[0].rows.length > 0)
            showRow(results[0].rows[0])
        else
            showPage(results[0].page.id)
    }

    Shortcut {
        sequences: ["Ctrl+F"]
        enabled: dialog.visible
        onActivated: searchField.forceActiveFocus()
    }
    Shortcut {
        sequence: "/"
        enabled: dialog.visible && !searchField.activeFocus && !dialog.textDialog.visible
        onActivated: searchField.forceActiveFocus()
    }
    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible && !dialog.textDialog.visible && !choiceMenu.visible
        onActivated: dialog.close()
    }

    // a menu field's choices
    MenuPopup {
        id: choiceMenu
        canvas: dialog.canvas
        minWidth: Tokens.dropdownMinWidth
    }
    function openChoiceMenu(button, entries) {
        choiceMenu.groups = [entries]
        choiceMenu.openBelow(button, true)
    }

    contentItem: Item {
        // --- the list: title, search field, categories ---
        Item {
            id: sidebar
            visible: dialog.split || !dialog.pageShown
            width: !dialog.split ? parent.width : dialog.wide ? Tokens.settingsSidebarWidth : Tokens.settingsSidebarWidthFullScreen
            height: parent.height

            Flickable {
                id: sidebarFlick
                anchors.fill: parent
                anchors.leftMargin: Tokens.settingsSidebarPaddingH
                anchors.rightMargin: Tokens.settingsSidebarPaddingH
                anchors.topMargin: Tokens.settingsSidebarPaddingTop
                anchors.bottomMargin: Tokens.settingsSidebarPaddingBottom
                contentHeight: sidebarColumn.height
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                Column {
                    id: sidebarColumn
                    width: sidebarFlick.width

                    Item {
                        width: parent.width
                        height: Tokens.settingsHeaderHeight
                        Text {
                            anchors.centerIn: parent
                            text: qsTr("Settings")
                            color: Tokens.settingsTitle
                            font.family: Tokens.fontFamily
                            font.pixelSize: Tokens.settingsHeaderSize
                        }
                    }

                    Item { width: 1; height: Tokens.searchFieldAbove }

                    T.TextField {
                        id: searchField
                        width: parent.width
                        height: Tokens.searchFieldHeight
                        leftPadding: Tokens.searchFieldTextInset
                        rightPadding: clearButton.visible ? Tokens.iconButtonSize + Tokens.buttonSpacing : Tokens.settingsTextInset
                        verticalAlignment: TextInput.AlignVCenter
                        color: Tokens.settingsText
                        selectionColor: Tokens.textSelection
                        selectedTextColor: color
                        cursorDelegate: TextCaret {}
                        font.family: Tokens.fontFamily
                        font.pixelSize: Tokens.bodyMediumSize
                        background: Rectangle {
                            radius: height / 2
                            color: Tokens.settingsSearchField
                            border.width: searchField.activeFocus ? 2 : 0
                            border.color: Tokens.fieldOutlineFocused
                        }
                        // the template draws no placeholder
                        Text {
                            x: searchField.leftPadding
                            anchors.verticalCenter: parent.verticalCenter
                            visible: searchField.text === "" && !searchField.preeditText
                            text: qsTr("Search settings")
                            color: Tokens.settingsSubtle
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
                            tooltip: dialog.canvas.translate("Clear")
                            contentColor: Tokens.settingsSubtle
                            onClicked: {
                                searchField.text = ""
                                searchField.forceActiveFocus()
                            }
                        }
                        onAccepted: dialog.activateFirstResult()
                    }

                    Item { width: 1; height: Tokens.searchFieldBelow }

                    Text {
                        visible: dialog.searching && dialog.results.length === 0
                        width: parent.width
                        topPadding: Tokens.settingsGroupLabelPaddingTop
                        leftPadding: Tokens.settingsGroupLabelPaddingStart
                        rightPadding: Tokens.settingsGroupLabelPaddingStart
                        text: qsTr("No settings match “%1”.").arg(searchField.text.trim())
                        color: Tokens.settingsSubtle
                        font.family: Tokens.fontFamily
                        font.pixelSize: Tokens.bodyMediumSize
                        wrapMode: Text.Wrap
                    }

                    Repeater {
                        model: Catalog.navGroups
                        Column {
                            id: navGroup
                            required property string modelData
                            // entries: a category, then (searching) its matching settings and "N more"
                            readonly property var entries: {
                                const list = []
                                if (!dialog.searching) {
                                    for (const page of dialog.pages)
                                        if (page.navGroup === modelData)
                                            list.push({ type: "category", page: page })
                                    return list
                                }
                                for (const result of dialog.results) {
                                    if (result.page.navGroup !== modelData)
                                        continue
                                    list.push({ type: "category", page: result.page })
                                    const shown = result.rows.slice(0, Tokens.maxSearchResults)
                                    for (const row of shown)
                                        list.push({ type: "result", page: result.page, row: row })
                                    if (result.rows.length > shown.length)
                                        list.push({ type: "more", page: result.page,
                                            count: result.rows.length - shown.length })
                                }
                                return list
                            }
                            visible: entries.length > 0
                            width: sidebarColumn.width
                            spacing: Tokens.settingsListGap

                            Text {
                                width: parent.width
                                topPadding: Tokens.settingsGroupLabelPaddingTop
                                bottomPadding: Tokens.settingsGroupLabelPaddingBottom - Tokens.settingsListGap
                                leftPadding: Tokens.settingsGroupLabelPaddingStart
                                text: navGroup.modelData
                                color: Tokens.settingsSubtle
                                font.family: Tokens.fontFamily
                                font.pixelSize: Tokens.labelLargeSize
                                font.weight: Tokens.labelLargeWeight
                            }

                            Repeater {
                                model: navGroup.entries
                                NavItem {
                                    required property var modelData
                                    required property int index
                                    width: navGroup.width
                                    first: index === 0
                                    last: index === navGroup.entries.length - 1
                                    result: modelData.type !== "category"
                                    icon: modelData.type === "category" ? modelData.page.icon : ""
                                    label: modelData.type === "category" ? Catalog.escapeHtml(modelData.page.label)
                                        : modelData.type === "more" ? qsTr("%n more", "", modelData.count)
                                        : Catalog.highlight(modelData.row.title, dialog.words)
                                    selected: modelData.type === "category" && modelData.page.id === dialog.currentPageId
                                        && (dialog.split || dialog.pageShown)
                                    onClicked: {
                                        if (modelData.type === "result")
                                            dialog.showRow(modelData.row)
                                        else
                                            dialog.showPage(modelData.page.id)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // --- the open page ---
        Rectangle {
            id: pane
            visible: dialog.split || dialog.pageShown
            x: dialog.split ? sidebar.width : (dialog.wide ? Tokens.settingsPaneMargin : 0)
            y: dialog.wide || dialog.split ? Tokens.settingsPaneMargin : 0
            width: parent.width - x - (dialog.wide || dialog.split ? Tokens.settingsPaneMargin : 0)
            height: parent.height - y - (dialog.wide || dialog.split ? Tokens.settingsPaneMargin : 0)
            radius: dialog.wide || dialog.split ? Tokens.settingsPaneCorner : 0
            color: Tokens.settingsPane
            clip: true

            Flickable {
                id: pageFlick
                anchors.fill: parent
                contentHeight: pageColumn.height + pageColumn.paddingTop + Tokens.settingsPagePaddingBottom
                boundsBehavior: Flickable.StopAtBounds

                Column {
                    id: pageColumn
                    readonly property real paddingH: pane.width < Tokens.settingsSplitWidth
                        ? Tokens.settingsPagePaddingHNarrow : Tokens.settingsPagePaddingH
                    // narrow (a phone): below the back button, which the title ran into
                    readonly property real paddingTop: dialog.split ? Tokens.settingsPagePaddingTop
                        : 2 * Tokens.settingsCloseInset + Tokens.iconButtonSize
                    width: Math.min(Tokens.settingsPageMaxWidth, pane.width - 2 * paddingH)
                    x: (pane.width - width) / 2
                    y: paddingTop
                    spacing: Tokens.settingsSectionGap

                    Column {
                        width: parent.width
                        Text {
                            width: parent.width
                            leftPadding: Tokens.settingsTextInset
                            // clear of the close button
                            rightPadding: Tokens.iconButtonSize
                            text: dialog.currentPage ? dialog.currentPage.label : ""
                            color: Tokens.settingsTitle
                            font.family: Tokens.titleFontFamily
                            font.variableAxes: { "wght": Tokens.titleWeight }
                            font.pixelSize: Tokens.settingsTitleSize
                            lineHeight: Tokens.settingsTitleLineHeight
                            lineHeightMode: Text.FixedHeight
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            visible: text !== ""
                            leftPadding: Tokens.settingsTextInset
                            rightPadding: Tokens.settingsTextInset
                            text: dialog.currentPage ? dialog.currentPage.subtitle : ""
                            color: Tokens.settingsSubtle
                            font.family: Tokens.fontFamily
                            font.pixelSize: Tokens.bodyMediumSize
                            wrapMode: Text.Wrap
                        }
                    }

                    Repeater {
                        model: dialog.currentPage ? dialog.currentPage.sections : []
                        Column {
                            id: section
                            required property var modelData
                            width: pageColumn.width

                            Text {
                                width: parent.width
                                visible: section.modelData.title !== ""
                                leftPadding: Tokens.settingsTextInset
                                bottomPadding: Tokens.settingsGroupLabelPaddingBottom
                                text: section.modelData.title
                                color: Tokens.settingsSubtle
                                font.family: Tokens.fontFamily
                                font.pixelSize: Tokens.labelLargeSize
                                font.weight: Tokens.labelLargeWeight
                            }
                            Column {
                                width: parent.width
                                spacing: Tokens.settingsListGap
                                Repeater {
                                    model: section.modelData.rows
                                    SettingRow {
                                        required property var modelData
                                        required property int index
                                        width: section.width
                                        entry: modelData
                                        canvas: dialog.canvas
                                        settings: dialog
                                        first: index === 0
                                        last: index === section.modelData.rows.length - 1
                                        matched: dialog.searching && !!dialog.matchedKeys[modelData.key]
                                    }
                                }
                            }
                        }
                    }
                }
            }

            IconButton {
                id: backButton
                visible: !dialog.split
                x: Tokens.settingsCloseInset
                y: Tokens.settingsCloseInset
                icon: "ic_menu_back"
                tooltip: dialog.canvas.translate("Back")
                onClicked: dialog.pageShown = false
            }
        }

        IconButton {
            // on the pane's corner, or the dialog's while the list shows alone
            x: (pane.visible ? pane.x + pane.width : parent.width) - width - Tokens.settingsCloseInset
            y: (pane.visible ? pane.y : 0) + Tokens.settingsCloseInset
            icon: "ic_menu_cancel"
            tooltip: dialog.canvas.translate("Close")
            onClicked: dialog.close()
        }
    }

    // a category or a search result in the sidebar's connected list
    component NavItem: Item {
        id: item
        property string label: ""     // StyledText
        property string icon: ""
        property bool selected: false
        property bool first: false
        property bool last: false
        property bool result: false
        signal clicked()

        height: result ? Tokens.settingsResultHeight : Tokens.settingsCategoryHeight
        readonly property bool hovered: mouse.containsMouse
        readonly property real restTop: first ? Tokens.settingsListOuterCorner : Tokens.settingsListInnerCorner
        readonly property real restBottom: last ? Tokens.settingsListOuterCorner : Tokens.settingsListInnerCorner
        readonly property real topCorner: selected ? height / 2 : hovered ? Tokens.menuItemActiveCorner : restTop
        readonly property real bottomCorner: selected ? height / 2 : hovered ? Tokens.menuItemActiveCorner : restBottom
        readonly property color contentColor: selected ? Tokens.textOnSettingsCategorySelected
            : result ? Tokens.settingsSubtle : Tokens.settingsText

        Rectangle {
            anchors.fill: parent
            topLeftRadius: item.topCorner
            topRightRadius: item.topCorner
            bottomLeftRadius: item.bottomCorner
            bottomRightRadius: item.bottomCorner
            color: item.selected ? Tokens.settingsCategorySelected : Tokens.settingsCategory
            Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
        }
        Rectangle {
            anchors.fill: parent
            topLeftRadius: item.topCorner
            topRightRadius: item.topCorner
            bottomLeftRadius: item.bottomCorner
            bottomRightRadius: item.bottomCorner
            color: item.contentColor
            opacity: mouse.pressed ? Tokens.pressedStateOpacity : item.hovered ? Tokens.hoverStateOpacity : 0
        }
        Icon {
            x: Tokens.settingsCategoryIconInset
            anchors.verticalCenter: parent.verticalCenter
            name: item.icon
            color: item.selected ? item.contentColor : Tokens.settingsSubtle
            size: Tokens.iconSize
        }
        Text {
            x: Tokens.settingsCategoryLabelInset
            width: parent.width - x - Tokens.settingsTextInset
            anchors.verticalCenter: parent.verticalCenter
            text: item.label
            textFormat: Text.RichText
            color: item.contentColor
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: item.result ? Font.Normal : Tokens.labelLargeWeight
            elide: Text.ElideRight
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: item.clicked()
        }
    }
}

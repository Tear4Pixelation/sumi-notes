import QtQuick
import Sumi

// The paper chooser (docs/agent/paper.md "Page layouts", the ugui LayoutChooser): the same entries, labels
//  and previews as the ugui Add Page popup, from the core (SumiCanvas.pageLayouts, image://paper/).
//  With recentFirst it opens on the short recent row - Same as previous, Default, the last layouts used, and
//  "More", which turns it into the full grid (back returns); without, it is the grid alone (Create Notebook).
//  The grid has the ugui popup's Margin line option.  A tap emits picked(layout) with the core's layout string;
//  what that does is the host's.  Built on the surface of whatever holds it (a menu group).
//  With `editable` (the Add Page menu), a right click or long press on a tile emits editRequested, and the
//  grid ends with "New layout" (layout "", the document's default) - the ugui tiles' editLayout.
Item {
    id: chooser

    required property SumiCanvas canvas
    property string colors: "doc"
    property bool recentFirst: true
    property string selectedLayout: ""
    property real maxHeight: 100000
    // the room across (a phone): fewer tiles to a row rather than a grid cut off at the screen's edge
    property real maxWidth: 100000
    //  Too narrow for two tiles beside the category labels, the labels go above their rows instead
    readonly property bool labelsAbove: maxWidth < Tokens.paperCategoryWidth + 2 * tileWidth + Tokens.paperTileGap
    readonly property real categoryColumnWidth: labelsAbove ? 0 : Tokens.paperCategoryWidth
    readonly property int tilesPerRow: Math.max(1, Math.min(Tokens.paperTilesPerRow,
        Math.floor((maxWidth - categoryColumnWidth + Tokens.paperTileGap) / (tileWidth + Tokens.paperTileGap))))
    readonly property int recentColumns: Math.max(1, Math.min(Tokens.paperRecentColumns,
        Math.floor((maxWidth + Tokens.paperTileGap) / (tileWidth + Tokens.paperTileGap))))
    property string title: qsTr("Choose Layout")
    property bool editable: false
    signal picked(string layout)
    signal editRequested(string layout, int customIdx, string description)

    property bool gridShown: !recentFirst
    property var recentEntries: []
    property var gridEntries: []
    property string revision: ""
    property bool marginLine: true

    // fresh on every open: recents and custom layouts change, the 1:1 halves follow the zoom, the colors the theme
    function reload() {
        revision = canvas.paperRevision()
        marginLine = canvas.layoutMarginLine()
        gridEntries = withNewLayout(canvas.pageLayouts(1))
        // at most columns x rows tiles, "More" taking the last slot (the ugui RECENT_COLS/RECENT_ROWS)
        const recentLimit = Tokens.paperRecentColumns * Tokens.paperRecentRows - 1
        recentEntries = recentFirst ? canvas.pageLayouts(0).slice(0, recentLimit) : []
        gridShown = !recentFirst
        gridFlick.contentY = 0
    }
    function setMarginLine(on) {
        canvas.setLayoutMarginLine(on)
        marginLine = on
        gridEntries = withNewLayout(canvas.pageLayouts(1))
    }
    // the "New layout" tile, after the custom layouts in their category (shown even with none yet, as ugui)
    function withNewLayout(entries) {
        if (!editable)
            return entries
        const custom = entries.find(entry => entry.customIdx >= 0)
        return entries.concat([{ newLayout: true, layout: "", label: qsTr("New layout"), customIdx: -1, description: "",
                                 category: custom ? custom.category : qsTr("Custom") }])
    }
    function edit(entry) {
        if (editable && !entry.more)
            editRequested(entry.layout, entry.customIdx, entry.description || "")
    }

    // the recent row's tiles and "More", in rows
    readonly property var recentRows: {
        const tiles = recentEntries.slice()
        tiles.push({ more: true })
        const rows = []
        for (let i = 0; i < tiles.length; i += chooser.recentColumns)
            rows.push(tiles.slice(i, i + chooser.recentColumns))
        return rows
    }
    // the grid's rows: each category's tiles, a few to a row, the category named on its first row only
    readonly property var gridRows: {
        const rows = []
        let start = 0
        while (start < gridEntries.length) {
            const category = gridEntries[start].category
            let end = start
            while (end < gridEntries.length && gridEntries[end].category === category)
                ++end
            for (let i = start; i < end; i += chooser.tilesPerRow)
                rows.push({ category: i === start ? category : "",
                            entries: gridEntries.slice(i, Math.min(end, i + chooser.tilesPerRow)) })
            start = end
        }
        return rows
    }
    readonly property real tileWidth: Tokens.paperPreviewWidth + 2 * Tokens.paperTilePadding
    readonly property real gridWidth: chooser.categoryColumnWidth
        + chooser.tilesPerRow * tileWidth + (chooser.tilesPerRow - 1) * Tokens.paperTileGap

    implicitWidth: gridShown ? gridWidth : recentColumn.implicitWidth
    implicitHeight: gridShown ? Math.min(maxHeight, header.height + gridColumn.implicitHeight) : recentColumn.implicitHeight

    Column {
        id: recentColumn
        visible: !chooser.gridShown
        spacing: Tokens.paperTileGap
        Repeater {
            model: chooser.recentRows
            Row {
                required property var modelData
                spacing: Tokens.paperTileGap
                Repeater {
                    model: parent.modelData
                    PaperTile {
                        required property var modelData
                        more: !!modelData.more
                        layout: modelData.layout || ""
                        label: modelData.more ? qsTr("More") : modelData.label
                        colors: chooser.colors
                        revision: chooser.revision
                        selected: !modelData.more && modelData.layout === chooser.selectedLayout
                        onClicked: modelData.more ? chooser.gridShown = true : chooser.picked(modelData.layout)
                        onSecondaryClicked: chooser.edit(modelData)
                    }
                }
            }
        }
    }

    Item {
        id: header
        visible: chooser.gridShown
        width: chooser.gridWidth
        height: Tokens.paperHeaderHeight

        IconButton {
            id: backButton
            visible: chooser.recentFirst
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            icon: "ic_menu_back"
            tooltip: chooser.canvas.translate("Back")
            contentColor: Tokens.menuText
            onClicked: chooser.gridShown = false
        }
        Text {
            anchors.left: chooser.recentFirst ? backButton.right : parent.left
            anchors.leftMargin: chooser.recentFirst ? Tokens.buttonSpacing : Tokens.menuItemPaddingH
            anchors.verticalCenter: parent.verticalCenter
            text: chooser.title
            color: Tokens.menuText
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
        // the ugui grid's Margin line option: lined and squared built-ins with or without their red line
        Row {
            anchors.right: parent.right
            anchors.rightMargin: Tokens.menuItemPaddingH
            anchors.verticalCenter: parent.verticalCenter
            spacing: Tokens.menuIconLabelGap
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Margin line")
                color: Tokens.menuText
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
            }
            SettingSwitch {
                anchors.verticalCenter: parent.verticalCenter
                checked: chooser.marginLine
                onToggled: chooser.setMarginLine(!chooser.marginLine)
            }
        }
    }

    Flickable {
        id: gridFlick
        visible: chooser.gridShown
        y: header.height
        width: chooser.gridWidth
        height: chooser.implicitHeight - header.height
        contentHeight: gridColumn.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: gridColumn
            spacing: Tokens.paperTileGap
            Repeater {
                model: chooser.gridRows
                Column {
                    id: gridRow
                    required property var modelData
                    // narrow: the category over its first row
                    Text {
                        visible: chooser.labelsAbove && gridRow.modelData.category !== ""
                        topPadding: Tokens.menuGroupPadding
                        bottomPadding: Tokens.menuGroupPadding
                        leftPadding: Tokens.menuItemPaddingH
                        text: gridRow.modelData.category
                        color: Tokens.paperCategoryLabel
                        font.family: Tokens.fontFamily
                        font.pixelSize: Tokens.labelMediumSize
                    }
                    Row {
                        spacing: Tokens.paperTileGap
                        Text {
                            visible: !chooser.labelsAbove
                            width: Tokens.paperCategoryWidth - Tokens.paperTileGap
                            height: chooser.tileWidth > 0 ? Tokens.paperTilePadding + Tokens.paperPreviewHeight : 0
                            leftPadding: Tokens.menuItemPaddingH
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            text: gridRow.modelData.category
                            color: Tokens.paperCategoryLabel
                            font.family: Tokens.fontFamily
                            font.pixelSize: Tokens.labelMediumSize
                        }
                        Repeater {
                            model: gridRow.modelData.entries
                            PaperTile {
                                required property var modelData
                                more: !!modelData.newLayout
                                layout: modelData.layout
                                label: modelData.label
                                colors: chooser.colors
                                revision: chooser.revision
                                selected: !modelData.newLayout && modelData.layout === chooser.selectedLayout
                                onClicked: modelData.newLayout ? chooser.edit(modelData) : chooser.picked(modelData.layout)
                                onSecondaryClicked: chooser.edit(modelData)
                            }
                        }
                    }
                }
            }
        }
    }
}

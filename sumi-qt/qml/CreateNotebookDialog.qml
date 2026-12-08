import QtQuick
import QtQuick.Templates as T
import QtQuick.Window
import QtQuick.Dialogs
import Sumi

// Create Notebook (docs/agent/document-library.md, the ugui CreateNotebookDialog in newdocdialog.cpp): a
//  Cover tile and a Pages tile (connected surfaces), the name, the tags as chips with "Add tags", and the
//  Cover switch.  It starts from what the core remembers (newDocCover, newDocCoverColor, newDocLayout) and
//  TagDocList's suggested name; Create goes through SumiCanvas.createNotebook, the ugui dialog's own path
//  (applyNewDocChoices: layout as document default and first page, cover, tags), which also remembers the
//  choices.  ask(initialTags) opens it; `created` fires once the notebook is open.
T.Popup {
    id: dialog

    required property SumiCanvas canvas
    required property TextDialog textDialog
    property var tags: []                  // the library's tag tree: [{id, name, depth}] (HomeScreen.tags)
    signal created()

    property var selectedTags: []
    property bool coverOn: true
    property color coverSeed: "transparent"
    property string layout: ""
    property var covers: []
    property string revision: ""
    property string errorText: ""

    function ask(initialTags) {
        const defaults = canvas.newNotebookDefaults()
        coverOn = defaults.coverOn
        coverSeed = defaults.coverSeed
        layout = defaults.layout
        covers = defaults.covers
        revision = canvas.paperRevision()
        selectedTags = (initialTags || []).slice()
        errorText = ""
        nameField.text = defaults.name || ""
        open()
        nameField.forceActiveFocus()
        nameField.selectAll()
    }
    function create() {
        const name = nameField.text.trim()
        if (name === "")
            return
        if (!canvas.createNotebook(name, selectedTags, coverOn, coverSeed, layout)) {
            errorText = qsTr("A document named “%1” already exists, or the name cannot be a file name.").arg(name)
            return
        }
        close()
        created()
    }
    function tagName(id) {
        const tag = tags.find(candidate => candidate.id === id)
        return tag ? tag.name : ""
    }
    function toggleTag(id) {
        selectedTags = selectedTags.includes(id) ? selectedTags.filter(other => other !== id) : selectedTags.concat([id])
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    width: Tokens.notebookDialogWidth
    padding: Tokens.dialogPadding
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible && !coverPopup.visible && !pagesPopup.visible
        onActivated: dialog.close()
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: Column {
        spacing: Tokens.dialogPadding

        Text {
            width: parent.width
            text: qsTr("Create Notebook")
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
        }

        Row {
            id: body
            width: parent.width
            spacing: Tokens.dialogPadding

            // the two tiles, joined like segmented buttons: the cover the library will show, and the pages
            Row {
                id: tiles
                spacing: Tokens.segmentGap

                NotebookTile {
                    id: coverTile
                    label: qsTr("Cover")
                    leading: true
                    enabled: dialog.coverOn
                    onClicked: coverPopup.openBelow(coverTile)

                    Rectangle {
                        visible: dialog.coverOn
                        anchors.fill: parent
                        radius: Tokens.notebookPreviewCorner
                        color: dialog.coverSeed
                        clip: true
                        Rectangle {
                            width: Tokens.notebookCoverBandWidth
                            height: parent.height
                            color: dialog.canvas.coverBand(dialog.coverSeed)
                            topLeftRadius: Tokens.notebookPreviewCorner
                            bottomLeftRadius: Tokens.notebookPreviewCorner
                        }
                    }
                    // with the cover off the tile stays, as an outline: turning it back on brings the color back
                    Rectangle {
                        visible: !dialog.coverOn
                        anchors.fill: parent
                        radius: Tokens.notebookPreviewCorner
                        color: "transparent"
                        border.width: 1
                        border.color: Tokens.noCoverOutline
                        Text {
                            anchors.centerIn: parent
                            text: qsTr("No cover")
                            color: Tokens.noCoverOutline
                            font.family: Tokens.fontFamily
                            font.pixelSize: Tokens.labelMediumSize
                        }
                    }
                }

                NotebookTile {
                    id: pagesTile
                    label: qsTr("Pages")
                    trailing: true
                    onClicked: pagesPopup.openBelow(pagesTile)

                    // the whole page in the app's colors, the core's drawing (as the ugui Pages tile)
                    Image {
                        anchors.fill: parent
                        sourceSize.width: Math.round(width * Screen.devicePixelRatio)
                        sourceSize.height: Math.round(height * Screen.devicePixelRatio)
                        source: dialog.layout === "" ? ""
                            : "image://paper/page/app/" + Tokens.notebookPreviewWidth + "x" + Tokens.notebookPreviewHeight
                              + "/" + encodeURIComponent(dialog.layout) + "?" + dialog.revision
                    }
                }
            }

            Column {
                id: fields
                width: Math.max(Tokens.notebookFieldsMinWidth, body.width - tiles.width - body.spacing)
                spacing: Tokens.notebookRowGap

                T.TextField {
                    id: nameField
                    width: parent.width
                    height: Tokens.fieldHeight
                    leftPadding: Tokens.fieldPaddingH
                    rightPadding: Tokens.fieldPaddingH
                    verticalAlignment: TextInput.AlignVCenter
                    color: Tokens.dialogTitle
                    selectionColor: Qt.alpha(Tokens.fieldOutlineFocused, 0.4)
                    selectedTextColor: Tokens.dialogTitle
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.bodyMediumSize + 2
                    placeholderText: qsTr("Name")
                    placeholderTextColor: Tokens.dialogText
                    background: Rectangle {
                        radius: Tokens.fieldCorner
                        color: "transparent"
                        border.width: nameField.activeFocus ? 2 : 1
                        border.color: dialog.errorText !== "" ? Tokens.dialogError
                            : nameField.activeFocus ? Tokens.fieldOutlineFocused : Tokens.fieldOutline
                    }
                    onTextChanged: dialog.errorText = ""
                    onAccepted: dialog.create()
                }

                Text {
                    visible: dialog.errorText !== ""
                    width: parent.width
                    text: dialog.errorText
                    wrapMode: Text.Wrap
                    color: Tokens.dialogError
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.labelMediumSize
                }

                // the tags the notebook will carry (the active tag to start with), then "Add tags"
                Flow {
                    width: parent.width
                    spacing: Tokens.tagChipSpacing
                    Repeater {
                        model: dialog.selectedTags.filter(id => dialog.tagName(id) !== "")
                        TagChip {
                            required property string modelData
                            text: dialog.tagName(modelData)
                            trailingIcon: "ic_menu_cancel"
                            onClicked: dialog.toggleTag(modelData)
                        }
                    }
                    TagChip {
                        id: addTagsChip
                        text: qsTr("Add tags")
                        leadingIcon: "ic_menu_plus"
                        outlined: true
                        onClicked: tagsMenu.openAt(addTagsChip, 0, addTagsChip.height + Tokens.menuOffset)
                    }
                }

                Item {
                    width: parent.width
                    height: Tokens.switchHeight
                    Text {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - coverSwitch.width - Tokens.menuIconLabelGap
                        text: qsTr("Show the cover in the library instead of the first page")
                        wrapMode: Text.Wrap
                        color: Tokens.dialogText
                        font.family: Tokens.fontFamily
                        font.pixelSize: Tokens.bodyMediumSize
                    }
                    SettingSwitch {
                        id: coverSwitch
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        checked: dialog.coverOn
                        onToggled: dialog.coverOn = !dialog.coverOn
                    }
                }
            }
        }

        Row {
            anchors.right: parent.right
            spacing: Tokens.buttonSpacing
            DialogButton { text: qsTr("Cancel"); onClicked: dialog.close() }
            DialogButton {
                text: qsTr("Create")
                enabled: nameField.text.trim() !== ""
                onClicked: dialog.create()
            }
        }
    }

    // --- the cover's swatches, as the ugui popup: each preset drawn as the cover it makes, then any color
    PickerPopup {
        id: coverPopup
        Column {
            spacing: Tokens.coverSwatchSpacing
            Grid {
                columns: Tokens.coverSwatchColumns
                spacing: Tokens.coverSwatchSpacing
                Repeater {
                    model: dialog.covers
                    Item {
                        id: swatch
                        required property var modelData
                        readonly property bool picked: Qt.colorEqual(modelData.seed, dialog.coverSeed)
                        width: Tokens.coverSwatchWidth + 2 * Tokens.swatchRingWidth
                        height: Tokens.coverSwatchHeight + 2 * Tokens.swatchRingWidth
                        Rectangle {
                            anchors.fill: parent
                            radius: Tokens.coverSwatchCorner + Tokens.swatchRingWidth
                            color: "transparent"
                            border.width: Tokens.swatchRingWidth
                            border.color: swatch.picked ? Tokens.swatchSelectedRing : "transparent"
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: Tokens.coverSwatchWidth
                            height: Tokens.coverSwatchHeight
                            radius: Tokens.coverSwatchCorner
                            color: swatch.modelData.seed
                            clip: true
                            Rectangle {
                                width: Tokens.coverSwatchBandWidth
                                height: parent.height
                                color: swatch.modelData.band
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                dialog.coverSeed = swatch.modelData.seed
                                coverPopup.close()
                            }
                        }
                    }
                }
            }
            DialogButton {
                text: qsTr("Custom Color…")
                tint: Tokens.menuText
                onClicked: {
                    coverPopup.close()
                    customColorDialog.selectedColor = dialog.coverSeed
                    customColorDialog.open()
                }
            }
        }
    }
    ColorDialog {
        id: customColorDialog
        title: qsTr("Cover Color")
        // a cover is one opaque color; the band is generated from it (cover.h)
        onAccepted: dialog.coverSeed = Qt.rgba(selectedColor.r, selectedColor.g, selectedColor.b, 1)
    }

    // --- the pages: the Add Page grid, a tap choosing the layout (document default and first page)
    PickerPopup {
        id: pagesPopup
        PaperChooser {
            id: pagesChooser
            canvas: dialog.canvas
            colors: "app"
            recentFirst: false
            title: qsTr("Page Layout")
            selectedLayout: dialog.layout
            maxHeight: pagesPopup.maxContentHeight
            onPicked: layout => {
                dialog.layout = layout
                pagesPopup.close()
            }
        }
        onAboutToShow: pagesChooser.reload()
    }

    // --- tags: the library's tags as a checklist, indented as the tree, and a new one
    MenuPopup {
        id: tagsMenu
        canvas: dialog.canvas
        minWidth: Tokens.dropdownMinWidth
        groups: {
            const tagGroup = dialog.tags.map(tag => ({
                text: " ".repeat(tag.depth) + tag.name,
                checked: dialog.selectedTags.includes(tag.id),
                onTriggered: () => dialog.toggleTag(tag.id)
            }))
            const createGroup = [{ text: qsTr("New Tag…"), icon: "ic_menu_plus", onTriggered: () => {
                dialog.textDialog.ask(qsTr("New Tag"), "", qsTr("Add"), name => {
                    const id = dialog.canvas.addTag(name, "")
                    if (id !== "")
                        dialog.selectedTags = dialog.selectedTags.concat([id])
                })
            } }]
            return tagGroup.length > 0 ? [tagGroup, createGroup] : [createGroup]
        }
    }

    // a tile: a fixed well the preview sits in, its label below; the pair joins like segmented buttons
    component NotebookTile: Item {
        id: notebookTile
        property string label: ""
        property bool leading: false
        property bool trailing: false
        default property alias content: well.data
        signal clicked()
        width: Tokens.notebookPreviewWidth + 2 * Tokens.notebookTilePadding
        height: Tokens.notebookTilePadding + Tokens.notebookPreviewHeight + Tokens.notebookTilePadding
            + tileLabel.implicitHeight + Tokens.notebookTilePadding
        opacity: enabled ? 1 : Tokens.disabledContentOpacity

        Rectangle {
            id: tileSurface
            anchors.fill: parent
            color: Tokens.notebookTile
            topLeftRadius: notebookTile.leading ? Tokens.notebookTileCorner : Tokens.notebookTileInnerCorner
            bottomLeftRadius: topLeftRadius
            topRightRadius: notebookTile.trailing ? Tokens.notebookTileCorner : Tokens.notebookTileInnerCorner
            bottomRightRadius: topRightRadius
        }
        Rectangle {
            anchors.fill: parent
            topLeftRadius: tileSurface.topLeftRadius
            bottomLeftRadius: tileSurface.bottomLeftRadius
            topRightRadius: tileSurface.topRightRadius
            bottomRightRadius: tileSurface.bottomRightRadius
            color: Tokens.notebookTileLabel
            opacity: tileMouse.pressed ? Tokens.pressedStateOpacity : tileMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Item {
            id: well
            x: Tokens.notebookTilePadding
            y: Tokens.notebookTilePadding
            width: Tokens.notebookPreviewWidth
            height: Tokens.notebookPreviewHeight
        }
        Text {
            id: tileLabel
            anchors.horizontalCenter: parent.horizontalCenter
            y: well.y + well.height + Tokens.notebookTilePadding
            text: notebookTile.label
            color: Tokens.notebookTileLabel
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
        MouseArea {
            id: tileMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: notebookTile.enabled
            onClicked: notebookTile.clicked()
        }
    }

    // M3 input chip (a tag, with a remove "x") or an outlined assist chip ("Add tags")
    component TagChip: Item {
        id: chip
        property string text: ""
        property string leadingIcon: ""
        property string trailingIcon: ""
        property bool outlined: false
        signal clicked()
        readonly property color contentColor: outlined ? Tokens.textOnAddTagChip : Tokens.textOnTagChip
        width: chipRow.implicitWidth + 2 * Tokens.tagChipPaddingH
        height: Tokens.tagChipHeight

        Rectangle {
            anchors.fill: parent
            radius: Tokens.tagChipCorner
            color: chip.outlined ? "transparent" : Tokens.tagChip
            border.width: chip.outlined ? 1 : 0
            border.color: Tokens.addTagChipOutline
        }
        Rectangle {
            anchors.fill: parent
            radius: Tokens.tagChipCorner
            color: chip.contentColor
            opacity: chipMouse.pressed ? Tokens.pressedStateOpacity : chipMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: Tokens.menuIconLabelGap
            Icon {
                visible: chip.leadingIcon !== ""
                anchors.verticalCenter: parent.verticalCenter
                name: chip.leadingIcon
                size: Tokens.tagChipIconSize
                color: chip.contentColor
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: chip.text
                color: chip.contentColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
            Icon {
                visible: chip.trailingIcon !== ""
                anchors.verticalCenter: parent.verticalCenter
                name: chip.trailingIcon
                size: Tokens.tagChipIconSize
                color: chip.contentColor
            }
        }
        MouseArea {
            id: chipMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: chip.clicked()
        }
    }

    // a picker opened from a tile, built like a menu (one group surface): below the tile, moved up and left
    //  to stay inside the window
    component PickerPopup: T.Popup {
        id: picker
        default property alias pickerContent: pickerBody.data
        readonly property real maxContentHeight: parent ? parent.height - 2 * Tokens.menuOffset
            - 2 * Tokens.menuGroupPadding : 0
        function openBelow(item) {
            const corner = item.mapToItem(parent, 0, item.height + Tokens.menuOffset)
            anchorPoint = corner
            open()
        }
        property point anchorPoint
        parent: T.Overlay.overlay
        modal: true
        dim: false
        closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
        padding: Tokens.menuGroupPadding
        x: Math.max(Tokens.menuOffset, Math.min(anchorPoint.x, parent.width - width - Tokens.menuOffset))
        y: Math.max(Tokens.menuOffset, Math.min(anchorPoint.y, parent.height - height - Tokens.menuOffset))
        implicitWidth: pickerBody.childrenRect.width + leftPadding + rightPadding
        implicitHeight: pickerBody.childrenRect.height + topPadding + bottomPadding
        Shortcut {
            sequence: "Escape"
            enabled: picker.visible
            onActivated: picker.close()
        }
        background: MenuSurface {}
        contentItem: Item { id: pickerBody }
    }
}

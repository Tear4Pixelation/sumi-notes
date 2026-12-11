import QtQuick
import QtQuick.Templates as T
import QtQuick.Window
import QtQuick.Dialogs
import Sumi

// Page Setup (the overflow menu; the ugui RulingDialog, rulingdialog.cpp): page size, ruling and, behind
//  Advanced, the page and rule colors, with the page drawn by the core beside them (image://paper/lens/, the
//  ugui preview with its magnifier).  openPage() edits the current page; OK is RulingDialog's own apply
//  (SumiCanvas.applyPageSetup: finishProps + setPageProperties, one undo step).
// openLayout() is the same dialog in layout mode (the ugui editLayout): a chooser tile's long press or the
//  grid's "New layout" - geometry only, no apply/default switches and no colors (a layout takes the
//  document's theme), OK saves it as a custom layout and an existing custom one gets Delete.
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    property bool layoutMode: false
    property int customIdx: -1
    property string titleText: qsTr("Page Setup")

    // what it opened with (SumiCanvas.pageSetupState), for "Current" and the screen sizes
    property var initial: ({})
    property real pageWidth: 0
    property real pageHeight: 0
    property real xRuling: 0
    property real yRuling: 0
    property real marginLeft: 0
    property real dotRadius: 0
    property bool staffPreset: false
    property color pageColor: "white"
    property color ruleColor: "blue"
    property string sizeLabel: ""
    property string rulingLabel: ""
    property bool applyAll: false
    property bool docDefault: false
    property bool globalDefault: false
    property bool advanced: false
    property var sizePresets: []
    property var rulingPresets: []
    property string revision: ""

    function openPage() {
        const state = canvas.pageSetupState()
        if (state.width === undefined)
            return
        start(state, false, -1, qsTr("Page Setup"))
    }
    function openLayout(layout, index, title) {
        const state = canvas.layoutSetupState(layout)
        if (state.width === undefined)
            return
        start(state, true, index, title)
    }
    function start(state, layout, index, title) {
        initial = state
        layoutMode = layout
        customIdx = index
        titleText = title
        pageWidth = state.width
        pageHeight = state.height
        xRuling = state.xRuling
        yRuling = state.yRuling
        marginLeft = state.marginLeft
        dotRadius = state.dotRadius
        staffPreset = state.staff
        pageColor = state.pageColor
        ruleColor = state.ruleColor
        sizeLabel = qsTr("Current")
        rulingLabel = state.customRuling ? qsTr("Custom") : qsTr("Current")
        applyAll = false
        docDefault = false
        globalDefault = false
        advanced = false
        sizePresets = canvas.pageSetupPresets(0)
        rulingPresets = canvas.pageSetupPresets(1)
        revision = canvas.paperRevision()
        bodyFlick.contentY = 0
        open()
    }
    function setupMap() {
        return { width: pageWidth, height: pageHeight, xRuling: xRuling, yRuling: yRuling, marginLeft: marginLeft,
                 dotRadius: dotRadius, staff: staffPreset, pageColor: pageColor, ruleColor: ruleColor }
    }
    function accept() {
        // a number still being typed is committed when its field loses focus
        contentItem.forceActiveFocus()
        if (layoutMode)
            canvas.saveEditedLayout(setupMap(), customIdx, false)
        else
            canvas.applyPageSetup(setupMap(), applyAll, docDefault, globalDefault)
        close()
    }
    function deleteLayout() {
        canvas.saveEditedLayout(setupMap(), customIdx, true)
        close()
    }

    // the ugui paper size combo: Current, the screen both ways, then the core's presets
    readonly property var sizeChoices: [
        { label: qsTr("Current"), width: initial.width, height: initial.height },
        { label: qsTr("Screen"), width: initial.screenWidth, height: initial.screenHeight },
        { label: qsTr("Screen (landscape)"), width: initial.screenHeight, height: initial.screenWidth }
    ].concat(sizePresets)
    function openSizeMenu(row) {
        choiceMenu.groups = [sizeChoices.map(choice => ({ text: choice.label, checked: choice.label === sizeLabel,
            onTriggered: () => {
                sizeLabel = choice.label
                pageWidth = choice.width
                pageHeight = choice.height
            } }))]
        choiceMenu.openBelow(row, true)
    }
    // the ruling combo: Current, then the presets (RulingDialog::setRuleType).  A preset is geometry only; it
    //  takes the document's rule color, as the ugui one does
    function openRulingMenu(row) {
        const entries = [{ text: qsTr("Current"), checked: rulingLabel === qsTr("Current"), onTriggered: () => pickRuling(-1) }]
        rulingPresets.forEach((preset, i) => entries.push({ text: preset.label, checked: rulingLabel === preset.label,
            onTriggered: () => pickRuling(i) }))
        choiceMenu.groups = [entries]
        choiceMenu.openBelow(row, true)
    }
    function pickRuling(index) {
        const preset = index >= 0 ? rulingPresets[index] : initial
        rulingLabel = index >= 0 ? preset.label : qsTr("Current")
        xRuling = preset.xRuling
        yRuling = preset.yRuling
        marginLeft = preset.marginLeft
        dotRadius = preset.dotRadius
        staffPreset = preset.staff
        if (index >= 0)
            ruleColor = initial.themeRuleColor
    }

    // a color for an image URL: 8 hex digits, ARGB
    function argbHex(color) {
        const value = Math.round(color.a * 255) * 16777216 + Math.round(color.r * 255) * 65536
            + Math.round(color.g * 255) * 256 + Math.round(color.b * 255)
        return value.toString(16).padStart(8, "0")
    }
    readonly property bool clips: visible && !layoutMode && canvas.pageSetupClips(setupMap(), applyAll)
    // the image is the page's own shape, so a landscape page sits in the middle of the well
    readonly property real pageAspect: pageWidth > 0 && pageHeight > 0 ? pageWidth / pageHeight
        : Tokens.pageSetupPreviewWidth / Tokens.pageSetupPreviewHeight
    readonly property int previewWidth: Math.floor(Math.min(Tokens.pageSetupPreviewWidth, Tokens.pageSetupPreviewHeight * pageAspect))
    readonly property int previewHeight: Math.floor(previewWidth / pageAspect)
    readonly property string previewSource: !visible ? ""
        : "image://paper/lens/doc/" + previewWidth + "x" + previewHeight + "/"
          + encodeURIComponent(canvas.pageSetupLayout(setupMap())) + "/" + argbHex(pageColor) + "-" + argbHex(ruleColor)
          + "?" + revision

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    padding: Tokens.dialogPadding

    readonly property real naturalWidth: previewWell.width + Tokens.dialogPadding + Tokens.formColumnWidth
        + (layoutMode ? 0 : Tokens.dialogPadding + Tokens.formColumnWidth) + leftPadding + rightPadding
    readonly property real roomHeight: parent ? parent.height - 2 * Tokens.dialogWindowMargin : 0
    width: parent ? Math.min(parent.width - 2 * Tokens.dialogWindowMargin, naturalWidth) : naturalWidth
    implicitHeight: Math.min(roomHeight, contentItem.implicitHeight + topPadding + bottomPadding)

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible && !choiceMenu.visible
        onActivated: dialog.close()
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dialog.visible && !choiceMenu.visible
        onActivated: dialog.accept()
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: Column {
        spacing: Tokens.dialogPadding

        Text {
            id: titleLabel
            width: parent.width
            text: dialog.titleText
            elide: Text.ElideRight
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
        }

        // scrolls when the window is too short; the parts wrap when it is too narrow
        Flickable {
            id: bodyFlick
            width: parent.width
            height: Math.max(0, Math.min(body.implicitHeight, dialog.roomHeight - dialog.topPadding - dialog.bottomPadding
                - titleLabel.height - buttons.height - 2 * Tokens.dialogPadding))
            implicitHeight: body.implicitHeight
            contentHeight: body.implicitHeight
            clip: contentHeight > height
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds

            Flow {
                id: body
                width: bodyFlick.width
                spacing: Tokens.dialogPadding

                // the page as it will be, with the magnifier showing the ruling at its size on screen
                Column {
                    id: previewWell
                    spacing: Tokens.formCaptionGap
                    Rectangle {
                        width: Tokens.pageSetupPreviewWidth + 2 * Tokens.formPreviewPadding
                        height: Tokens.pageSetupPreviewHeight + 2 * Tokens.formPreviewPadding
                        radius: Tokens.formPreviewCorner
                        color: Tokens.formPreview
                        Image {
                            anchors.centerIn: parent
                            width: dialog.previewWidth
                            height: dialog.previewHeight
                            sourceSize.width: Math.round(width * Screen.devicePixelRatio)
                            sourceSize.height: Math.round(height * Screen.devicePixelRatio)
                            source: dialog.previewSource
                            cache: false
                        }
                    }
                    Text {
                        width: Tokens.pageSetupPreviewWidth + 2 * Tokens.formPreviewPadding
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: qsTr("Magnified: actual size on screen")
                        color: Tokens.formSubtle
                        font.family: Tokens.fontFamily
                        font.pixelSize: Tokens.labelMediumSize
                    }
                }

                // size and ruling
                Column {
                    width: Math.min(Tokens.formColumnWidth, body.width)
                    spacing: Tokens.formSectionGap

                    Column {
                        width: parent.width
                        spacing: Tokens.settingsListGap
                        FormRow {
                            id: sizeRow
                            label: qsTr("Page size")
                            first: true
                            clickable: true
                            onClicked: dialog.openSizeMenu(sizeRow)
                            MenuValue { text: dialog.sizeLabel }
                        }
                        FormRow {
                            label: qsTr("Width")
                            NumberField {
                                value: dialog.pageWidth
                                step: dialog.initial.xRuling > 0 ? dialog.initial.xRuling : 50
                                onModified: value => { dialog.pageWidth = value; dialog.sizeLabel = qsTr("Custom") }
                            }
                        }
                        FormRow {
                            label: qsTr("Height")
                            last: true
                            NumberField {
                                value: dialog.pageHeight
                                step: dialog.initial.yRuling > 0 ? dialog.initial.yRuling : 50
                                onModified: value => { dialog.pageHeight = value; dialog.sizeLabel = qsTr("Custom") }
                            }
                        }
                    }
                    Text {
                        visible: dialog.clips
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("This page size will clip content!")
                        color: Tokens.formWarning
                        font.family: Tokens.fontFamily
                        font.pixelSize: Tokens.bodyMediumSize
                    }

                    Column {
                        width: parent.width
                        spacing: Tokens.settingsListGap
                        FormRow {
                            id: rulingRow
                            label: qsTr("Ruling")
                            first: true
                            // a custom ruling has no presets (the ugui combo only says "Custom")
                            clickable: !dialog.initial.customRuling
                            onClicked: dialog.openRulingMenu(rulingRow)
                            MenuValue { text: dialog.rulingLabel; chevron: rulingRow.clickable }
                        }
                        FormRow {
                            label: qsTr("X Ruling")
                            NumberField {
                                value: dialog.xRuling
                                step: 10
                                to: 200
                                onModified: value => { dialog.xRuling = value; dialog.rulingLabel = qsTr("Custom") }
                            }
                        }
                        FormRow {
                            label: qsTr("Y Ruling")
                            NumberField {
                                value: dialog.yRuling
                                step: 10
                                to: 200
                                onModified: value => { dialog.yRuling = value; dialog.rulingLabel = qsTr("Custom") }
                            }
                        }
                        FormRow {
                            label: qsTr("Left Margin")
                            NumberField {
                                value: dialog.marginLeft
                                step: 10
                                onModified: value => { dialog.marginLeft = value; dialog.rulingLabel = qsTr("Custom") }
                            }
                        }
                        FormRow {
                            label: qsTr("Dot Radius")
                            last: true
                            NumberField {
                                value: dialog.dotRadius
                                step: 0.5
                                to: 20
                                decimals: 2
                                onModified: value => { dialog.dotRadius = value; dialog.rulingLabel = qsTr("Custom") }
                            }
                        }
                    }
                }

                // where it goes, and the colors behind Advanced (the theme sets them, so they are the exception)
                Column {
                    visible: !dialog.layoutMode
                    width: Math.min(Tokens.formColumnWidth, body.width)
                    spacing: Tokens.formSectionGap

                    Column {
                        width: parent.width
                        spacing: Tokens.settingsListGap
                        SwitchRow {
                            label: dialog.initial.selectedPages ? qsTr("Apply to selected pages") : qsTr("Apply to all existing pages")
                            first: true
                            checked: dialog.applyAll
                            onToggled: dialog.applyAll = !dialog.applyAll
                        }
                        SwitchRow {
                            label: qsTr("Document default")
                            checked: dialog.docDefault
                            onToggled: dialog.docDefault = !dialog.docDefault
                        }
                        SwitchRow {
                            label: qsTr("Global default")
                            last: true
                            checked: dialog.globalDefault
                            onToggled: dialog.globalDefault = !dialog.globalDefault
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: Tokens.settingsListGap
                        SwitchRow {
                            label: qsTr("Advanced settings")
                            first: true
                            last: !dialog.advanced
                            checked: dialog.advanced
                            onToggled: dialog.advanced = !dialog.advanced
                        }
                        FormRow {
                            visible: dialog.advanced
                            label: qsTr("Page Color")
                            clickable: true
                            onClicked: colorDialog.edit("page")
                            Swatch { color: dialog.pageColor }
                        }
                        FormRow {
                            visible: dialog.advanced
                            label: qsTr("Rule Color")
                            last: true
                            clickable: true
                            onClicked: colorDialog.edit("rule")
                            Swatch { color: dialog.ruleColor }
                        }
                    }
                }
            }
        }

        Item {
            id: buttons
            width: parent.width
            height: Tokens.textButtonHeight
            DialogButton {
                visible: dialog.layoutMode && dialog.customIdx >= 0
                anchors.left: parent.left
                text: qsTr("Delete")
                tint: Tokens.dialogError
                onClicked: dialog.deleteLayout()
            }
            Row {
                anchors.right: parent.right
                spacing: Tokens.buttonSpacing
                DialogButton { text: qsTr("Cancel"); onClicked: dialog.close() }
                DialogButton { text: qsTr("OK"); onClicked: dialog.accept() }
            }
        }
    }

    // the size and ruling choices
    MenuPopup {
        id: choiceMenu
        canvas: dialog.canvas
        minWidth: Tokens.dropdownMinWidth
    }

    ColorDialog {
        id: colorDialog
        property string target: ""
        function edit(which) {
            target = which
            selectedColor = which === "page" ? dialog.pageColor : dialog.ruleColor
            title = which === "page" ? qsTr("Page Color") : qsTr("Rule Color")
            open()
        }
        onAccepted: {
            if (target === "page")
                dialog.pageColor = Qt.rgba(selectedColor.r, selectedColor.g, selectedColor.b, 1)
            else
                dialog.ruleColor = selectedColor
        }
    }

    // a menu field's value: the choice and a chevron
    component MenuValue: Row {
        property alias text: valueText.text
        property bool chevron: true
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        spacing: Tokens.buttonSpacing
        rightPadding: Tokens.formRowPaddingH / 2
        Text {
            id: valueText
            anchors.verticalCenter: parent.verticalCenter
            color: Tokens.formSubtle
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyMediumSize
        }
        Icon {
            visible: parent.chevron
            anchors.verticalCenter: parent.verticalCenter
            name: "chevron_down"
            color: Tokens.formSubtle
            size: Tokens.iconSize
        }
    }

    // a color well
    component Swatch: Rectangle {
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        width: Tokens.formSwatchSize
        height: Tokens.formSwatchSize
        radius: width / 2
        border.width: 1
        border.color: Tokens.fieldOutline
    }
}

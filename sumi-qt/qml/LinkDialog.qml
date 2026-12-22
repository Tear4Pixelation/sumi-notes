import QtQuick
import QtQuick.Templates as T
import QtQuick.Dialogs
import Sumi

// Create Link (the ugui LinkDialog, docs/agent/links.md): what the selection links to - an outline entry of
//  this document, a page of any document, or a URL - and the link's colour.  The core holds the dialog's
//  model (LinkModel): it asks for the dialog (canvas.linkRevision), says what it starts from (linkState, the
//  selection's own link parsed back), counts another document's pages, and makes the link on OK through
//  LinkModel::apply, the ugui OK's own code - one undo step, the page anchor in it, and an unchanged OK
//  keeping the old href.  Connected groups: the type as a button group, the target as joined rows, the colour.
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    // the session, read from the core at each open
    property int type: 1                 // 0 Outline, 1 Page, 2 URL
    property var outline: []             // [{title, level, page}]
    property int outlineIndex: 0
    property var documents: []           // names; the first ("") is this document
    property int docIndex: 0
    property int page: 0                 // 0-based
    property int pageCount: 1
    property color linkColor: "transparent"
    property bool accepting: false

    readonly property var typeLabels: [qsTr("Outline"), qsTr("Page"), qsTr("URL")]
    readonly property bool canAccept: type === 0 ? outline.length > 0
        : type === 1 ? pageCount > 0 : urlField.text.trim() !== ""

    readonly property int wantedRevision: canvas.linkRevision
    onWantedRevisionChanged: wantedRevision !== 0 ? start() : close()

    function start() {
        const state = canvas.linkState()
        if (state.type === undefined)
            return
        outline = canvas.linkOutline()
        documents = canvas.linkDocuments()
        type = state.type
        outlineIndex = Math.max(0, state.outlineIndex)
        docIndex = state.docIndex
        page = state.page
        pageCount = state.pageCount
        linkColor = state.color
        urlField.text = state.url
        accepting = false
        open()
        if (type === 2)
            urlField.forceActiveFocus()
        outlineList.positionViewAtIndex(outlineIndex, ListView.Contain)
    }
    function accept() {
        if (!canAccept)
            return
        accepting = true
        if (canvas.acceptLink(linkColor, type, outlineIndex, docIndex, page, urlField.text.trim()))
            close()
        else
            accepting = false
    }
    function selectDocument(index) {
        if (index === docIndex)
            return
        const count = canvas.linkSelectDocument(index)
        if (count < 0)
            return  // unreadable: the core said so, the choice stays
        docIndex = index
        pageCount = count
        page = 0
    }
    function setPage(value) {
        page = Math.max(0, Math.min(pageCount - 1, value))
    }
    function documentName(index) {
        return documents[index] === "" ? qsTr("This Document") : documents[index]
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    width: Math.min(Tokens.linkDialogWidth, parent ? parent.width - 2 * Tokens.dialogWindowMargin : Tokens.linkDialogWidth)
    padding: Tokens.dialogPadding
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    onClosed: {
        if (!accepting)
            canvas.cancelLink()
        accepting = false
    }

    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dialog.visible && !documentPicker.visible
        onActivated: dialog.accept()
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: Column {
        spacing: Tokens.linkSectionGap

        Text {
            width: parent.width
            text: qsTr("Create Link")
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
        }

        // what kind of target: a connected button group, the active one a full pill in primary
        Row {
            id: typeRow
            width: parent.width
            spacing: Tokens.linkListGap
            Repeater {
                model: dialog.typeLabels
                ChoiceButton {
                    required property string modelData
                    required property int index
                    width: (typeRow.width - (dialog.typeLabels.length - 1) * typeRow.spacing) / dialog.typeLabels.length
                    text: modelData
                    selected: dialog.type === index
                    first: index === 0
                    last: index === dialog.typeLabels.length - 1
                    onClicked: {
                        dialog.type = index
                        if (index === 2)
                            urlField.forceActiveFocus()
                    }
                }
            }
        }

        // --- Outline: this document's entries, indented by level; the picked one primary, the entry of the
        //  page you are on in the current colour
        Item {
            visible: dialog.type === 0
            width: parent.width
            height: dialog.outline.length > 0 ? outlineList.height : emptyRow.height
            ListView {
                id: outlineList
                width: parent.width
                height: Math.min(count, Tokens.linkListMaxRows) * (Tokens.linkRowHeight + spacing) - spacing
                visible: count > 0
                clip: true
                spacing: Tokens.linkListGap
                boundsBehavior: Flickable.StopAtBounds
                model: dialog.outline
                delegate: LinkRow {
                    required property var modelData
                    required property int index
                    width: outlineList.width
                    first: index === 0
                    last: index === outlineList.count - 1
                    indent: modelData.level * Tokens.linkIndent
                    text: modelData.title
                    trailingText: String(modelData.page + 1)
                    selected: dialog.outlineIndex === index
                    current: modelData.page + 1 === dialog.canvas.currentPage
                    onClicked: dialog.outlineIndex = index
                }
            }
            LinkRow {
                id: emptyRow
                visible: dialog.outline.length === 0
                width: parent.width
                first: true
                last: true
                enabled: false
                text: qsTr("No outline entries")
            }
        }

        // --- Page: a document (this one, the other open tabs, any picked file, "Other Document…") and its page
        Column {
            visible: dialog.type === 1
            width: parent.width
            spacing: Tokens.linkListGap

            ListView {
                id: documentList
                width: parent.width
                // the documents and "Other Document…", scrolling past linkListMaxRows
                height: Math.min(count + 1, Tokens.linkListMaxRows) * (Tokens.linkRowHeight + spacing) - spacing
                clip: true
                spacing: Tokens.linkListGap
                boundsBehavior: Flickable.StopAtBounds
                model: dialog.documents
                delegate: LinkRow {
                    required property int index
                    width: documentList.width
                    first: index === 0
                    icon: "ic_menu_document"
                    text: dialog.documentName(index)
                    selected: dialog.docIndex === index
                    current: index === 0
                    onClicked: dialog.selectDocument(index)
                }
                footer: Item {
                    width: documentList.width
                    height: Tokens.linkRowHeight + documentList.spacing
                    LinkRow {
                        y: documentList.spacing
                        width: parent.width
                        icon: "ic_menu_folder"
                        text: qsTr("Other Document…")
                        onClicked: {
                            documentPicker.currentFolder = dialog.canvas.pickerFolder()
                            documentPicker.open()
                        }
                    }
                }
            }

            // the page: - number + and the count, the group's last row
            Item {
                width: parent.width
                height: Tokens.linkRowHeight
                Rectangle {
                    anchors.fill: parent
                    color: Tokens.linkRow
                    topLeftRadius: Tokens.linkListInnerCorner
                    topRightRadius: Tokens.linkListInnerCorner
                    bottomLeftRadius: Tokens.linkListOuterCorner
                    bottomRightRadius: Tokens.linkListOuterCorner
                }
                Item {
                    anchors.left: parent.left
                    anchors.right: pageCountText.left
                    height: parent.height
                    StepperField {
                        label: qsTr("Page")
                        valueText: String(dialog.page + 1)
                        onStepped: steps => dialog.setPage(dialog.page + steps)
                        onEdited: text => {
                            const value = parseInt(text)
                            if (!isNaN(value))
                                dialog.setPage(value - 1)
                        }
                    }
                }
                Text {
                    id: pageCountText
                    anchors.right: parent.right
                    anchors.rightMargin: Tokens.menuItemPaddingH
                    anchors.verticalCenter: parent.verticalCenter
                    width: Tokens.linkPageCountWidth
                    text: qsTr("of %1").arg(dialog.pageCount)
                    color: Tokens.linkRowSubtle
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.labelLargeSize
                }
            }
        }

        // --- URL: free text
        T.TextField {
            id: urlField
            visible: dialog.type === 2
            width: parent.width
            height: Tokens.fieldHeight
            leftPadding: Tokens.fieldPaddingH
            rightPadding: Tokens.fieldPaddingH
            verticalAlignment: TextInput.AlignVCenter
            color: Tokens.dialogTitle
            selectionColor: Tokens.textSelection
            selectedTextColor: color
            cursorDelegate: TextCaret {}
            selectByMouse: true
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.bodyLargeSize
            placeholderText: qsTr("https://")
            placeholderTextColor: Tokens.dialogText
            background: Rectangle {
                radius: Tokens.fieldCorner
                color: "transparent"
                border.width: urlField.activeFocus ? 2 : 1
                border.color: urlField.activeFocus ? Tokens.fieldOutlineFocused : Tokens.fieldOutline
            }
            onAccepted: dialog.accept()
        }

        // --- the link's colour: the pen's swatches, the link's own colour ringed, then any colour
        Item {
            width: parent.width
            height: Tokens.linkRowHeight
            Rectangle {
                anchors.fill: parent
                radius: Tokens.linkListOuterCorner
                color: Tokens.linkRow
            }
            Text {
                id: colorLabel
                anchors.left: parent.left
                anchors.leftMargin: Tokens.menuSearchFieldIconInset
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Color")
                color: Tokens.textOnLinkRow
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
            Flickable {
                anchors.left: colorLabel.right
                anchors.leftMargin: Tokens.menuIconLabelGap
                anchors.right: parent.right
                anchors.rightMargin: Tokens.menuGroupPadding
                height: parent.height
                clip: true
                contentWidth: swatchRow.width
                boundsBehavior: Flickable.StopAtBounds
                Row {
                    id: swatchRow
                    anchors.verticalCenter: parent.verticalCenter
                    // the link's colour first when it is none of the swatches, so it is always there to keep
                    Repeater {
                        model: {
                            const swatches = dialog.canvas.swatches.slice()
                            if (dialog.linkColor.a > 0 && !swatches.some(swatch => Qt.colorEqual(swatch, dialog.linkColor)))
                                swatches.unshift(dialog.linkColor)
                            return swatches
                        }
                        ColorCell {
                            required property color modelData
                            swatch: modelData
                            picked: Qt.colorEqual(modelData, dialog.linkColor)
                            onClicked: dialog.linkColor = modelData
                        }
                    }
                    Item {
                        width: Tokens.colorCellSize
                        height: Tokens.colorCellSize
                        Rectangle {
                            anchors.fill: parent
                            radius: width / 2
                            color: Tokens.textOnLinkRow
                            opacity: customMouse.pressed ? Tokens.pressedStateOpacity : customMouse.containsMouse ? Tokens.hoverStateOpacity : 0
                        }
                        Icon {
                            anchors.centerIn: parent
                            name: "ic_menu_add_color"
                            color: Tokens.linkRowSubtle
                            size: Tokens.menuIconSize
                        }
                        MouseArea {
                            id: customMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                customColorDialog.selectedColor = dialog.linkColor
                                customColorDialog.open()
                            }
                        }
                    }
                }
            }
        }

        Row {
            anchors.right: parent.right
            spacing: Tokens.buttonSpacing
            DialogButton { text: qsTr("Cancel"); onClicked: dialog.close() }
            DialogButton {
                text: qsTr("OK")
                enabled: dialog.canAccept
                onClicked: dialog.accept()
            }
        }
    }

    ColorDialog {
        id: customColorDialog
        title: qsTr("Link Color")
        onAccepted: dialog.linkColor = Qt.rgba(selectedColor.r, selectedColor.g, selectedColor.b, 1)
    }

    // "Other Document…": any Sumi document; the core counts its pages and lists it, picked
    FileDialog {
        id: documentPicker
        title: qsTr("Link to Document")
        popupType: T.Popup.Item   // Qt's own dialog inside the window (a native one is unaffected)
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Sumi documents (*.svgz *.svg *.html *.htm)")]
        onAccepted: {
            const index = dialog.canvas.linkAddDocument(selectedFile)
            if (index < 0)
                return
            dialog.documents = dialog.canvas.linkDocuments()
            const state = dialog.canvas.linkState()
            dialog.docIndex = index
            dialog.pageCount = state.pageCount
            dialog.page = 0
            documentList.positionViewAtIndex(index, ListView.Contain)
        }
    }

    // a connected button group's button: the active one a full pill in primary
    component ChoiceButton: Item {
        id: choice
        property string text: ""
        property bool selected: false
        property bool first: false
        property bool last: false
        signal clicked()
        implicitHeight: Tokens.choiceHeight
        height: Tokens.choiceHeight
        readonly property real outer: height / 2
        readonly property real startCorner: selected || first ? outer : Tokens.choiceInnerCorner
        readonly property real endCorner: selected || last ? outer : Tokens.choiceInnerCorner
        readonly property color contentColor: selected ? Tokens.textOnLinkChoiceSelected : Tokens.textOnLinkChoice

        Rectangle {
            anchors.fill: parent
            topLeftRadius: choice.startCorner
            bottomLeftRadius: choice.startCorner
            topRightRadius: choice.endCorner
            bottomRightRadius: choice.endCorner
            color: choice.selected ? Tokens.linkChoiceSelected : Tokens.linkChoice
            Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
        }
        Rectangle {
            anchors.fill: parent
            topLeftRadius: choice.startCorner
            bottomLeftRadius: choice.startCorner
            topRightRadius: choice.endCorner
            bottomRightRadius: choice.endCorner
            color: choice.contentColor
            opacity: choiceMouse.pressed ? Tokens.pressedStateOpacity : choiceMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Text {
            anchors.centerIn: parent
            text: choice.text
            color: choice.contentColor
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
        MouseArea {
            id: choiceMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: choice.clicked()
        }
    }

    // a target row: a surface of its own, joined to its neighbours (outer corners at the group's ends); the
    //  picked target in primary, where you are (this document, the current page's entry) in the current colour
    component LinkRow: Item {
        id: row
        property string text: ""
        property string trailingText: ""
        property string icon: ""
        property real indent: 0
        property bool selected: false
        property bool current: false
        property bool first: false
        property bool last: false
        signal clicked()
        height: Tokens.linkRowHeight
        readonly property real contentOpacity: enabled ? 1 : Tokens.disabledContentOpacity
        readonly property real topCorner: first ? Tokens.linkListOuterCorner : Tokens.linkListInnerCorner
        readonly property real bottomCorner: last ? Tokens.linkListOuterCorner : Tokens.linkListInnerCorner
        readonly property color contentColor: !enabled ? Tokens.disabledContent : selected ? Tokens.textOnLinkRowSelected
            : current ? Tokens.textOnCurrent : Tokens.textOnLinkRow

        Rectangle {
            id: rowSurface
            anchors.fill: parent
            topLeftRadius: row.topCorner
            topRightRadius: row.topCorner
            bottomLeftRadius: row.bottomCorner
            bottomRightRadius: row.bottomCorner
            color: row.selected ? Tokens.linkRowSelected : row.current ? Tokens.currentContainer : Tokens.linkRow
            Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
        }
        Rectangle {
            anchors.fill: parent
            topLeftRadius: row.topCorner
            topRightRadius: row.topCorner
            bottomLeftRadius: row.bottomCorner
            bottomRightRadius: row.bottomCorner
            color: row.contentColor
            opacity: rowMouse.pressed ? Tokens.pressedStateOpacity : rowMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Icon {
            id: rowIcon
            opacity: row.contentOpacity
            visible: row.icon !== ""
            anchors.left: parent.left
            anchors.leftMargin: Tokens.menuItemPaddingH + row.indent
            anchors.verticalCenter: parent.verticalCenter
            name: row.icon
            color: row.selected || row.current || !row.enabled ? row.contentColor : Tokens.linkRowSubtle
            size: Tokens.menuIconSize
        }
        Text {
            anchors.left: row.icon !== "" ? rowIcon.right : parent.left
            anchors.leftMargin: row.icon !== "" ? Tokens.menuIconLabelGap : Tokens.menuItemPaddingH + row.indent
            anchors.right: trailing.left
            anchors.rightMargin: Tokens.menuTrailingGap
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: row.text
            color: row.contentColor
            opacity: row.contentOpacity
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
        Text {
            id: trailing
            opacity: row.contentOpacity
            anchors.right: parent.right
            anchors.rightMargin: Tokens.menuItemPaddingH
            anchors.verticalCenter: parent.verticalCenter
            text: row.trailingText
            color: row.selected || row.current || !row.enabled ? row.contentColor : Tokens.linkRowSubtle
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelMediumSize
        }
        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: row.enabled
            onClicked: row.clicked()
        }
    }

    // a colour: a dot in its 40 target, ringed when it is the link's
    component ColorCell: Item {
        id: cell
        property color swatch: "transparent"
        property bool picked: false
        signal clicked()
        width: Tokens.colorCellSize
        height: Tokens.colorCellSize
        Rectangle {
            anchors.centerIn: parent
            width: Tokens.colorCellDot + 2 * Tokens.colorCellRingInset + 2 * Tokens.swatchRingWidth
            height: width
            radius: width / 2
            color: "transparent"
            border.width: Tokens.swatchRingWidth
            border.color: cell.picked ? Tokens.colorCellRing : "transparent"
        }
        Rectangle {
            anchors.centerIn: parent
            width: Tokens.colorCellDot
            height: width
            radius: cellMouse.containsMouse ? Tokens.colorCellDotCorner : width / 2
            color: cell.swatch
            border.width: 1
            border.color: Tokens.colorCellOutline
            Behavior on radius { NumberAnimation { duration: Tokens.effectsDuration } }
        }
        MouseArea {
            id: cellMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: cell.clicked()
        }
    }
}

import QtQuick
import QtQuick.Templates as T
import QtQuick.Window
import Sumi

// Change Margin (the overflow menu, offered while the page has a margin line; the ugui MarginDialog in
//  rulingdialog.cpp): the current page's margin in line heights, snapped to whole lines unless that is turned
//  off, with the page drawn by the core beside it.  OK is MarginDialog::applyMargin (one undo step).
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    property var page: ({})       // SumiCanvas.pageSetupState() at open: the preview's page
    property real lines: 1
    property real maxLines: 1
    property bool snap: true
    property string revision: ""

    function ask() {
        const state = canvas.marginState()
        const setup = canvas.pageSetupState()
        if (state.lines === undefined || setup.width === undefined)
            return
        page = setup
        // starts on the page's real margin; snapping applies once the value changes or the switch is turned on
        lines = state.lines
        maxLines = state.maxLines
        snap = true
        revision = canvas.paperRevision()
        open()
    }
    // MarginDialog::valueChanged: snapped, a step from a fractional value lands on the whole line in its
    //  direction (2.5 -> 3, not 3.5 rounded to 4)
    function setLines(value) {
        if (snap) {
            if (Math.abs(Math.abs(value - lines) - 1) < 0.01)
                value = value > lines ? Math.floor(value) : Math.ceil(value)
            value = Math.max(1, Math.round(value))
        }
        lines = Math.min(maxLines, Math.max(snap ? 1 : 0.25, value))
    }
    function accept() {
        contentItem.forceActiveFocus()  // commits a number still being typed
        canvas.applyMargin(lines, snap)
        close()
    }

    function argbHex(color) {
        const value = Math.round(color.a * 255) * 16777216 + Math.round(color.r * 255) * 65536
            + Math.round(color.g * 255) * 256 + Math.round(color.b * 255)
        return value.toString(16).padStart(8, "0")
    }
    readonly property real pageAspect: page.width > 0 && page.height > 0 ? page.width / page.height
        : Tokens.marginPreviewWidth / Tokens.marginPreviewHeight
    readonly property int previewWidth: Math.floor(Math.min(Tokens.marginPreviewWidth, Tokens.marginPreviewHeight * pageAspect))
    readonly property int previewHeight: Math.floor(previewWidth / pageAspect)
    readonly property string previewSource: {
        if (!visible || page.width === undefined)
            return ""
        const shown = Object.assign({}, page, { marginLeft: lines * page.yRuling })
        return "image://paper/page/doc/" + previewWidth + "x" + previewHeight + "/"
            + encodeURIComponent(canvas.pageSetupLayout(shown)) + "/" + argbHex(page.pageColor) + "-"
            + argbHex(page.ruleColor) + "?" + revision
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    padding: Tokens.dialogPadding
    readonly property real naturalWidth: previewWell.width + Tokens.dialogPadding + Tokens.formColumnWidth + leftPadding + rightPadding
    // a phone: as wide as the window allows, the preview over the fields (the Flow below wraps)
    width: parent ? Math.min(parent.width - 2 * Tokens.dialogWindowMargin, naturalWidth) : naturalWidth
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible
        onActivated: dialog.close()
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dialog.visible
        onActivated: dialog.accept()
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: Column {
        spacing: Tokens.dialogPadding

        Text {
            width: parent.width
            text: qsTr("Change Margin")
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
        }

        Flow {
            id: body
            width: parent.width
            spacing: Tokens.dialogPadding

            Rectangle {
                id: previewWell
                width: Tokens.marginPreviewWidth + 2 * Tokens.formPreviewPadding
                height: Tokens.marginPreviewHeight + 2 * Tokens.formPreviewPadding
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

            Column {
                width: Math.min(Tokens.formColumnWidth, body.width)
                spacing: Tokens.formCaptionGap

                Column {
                    width: parent.width
                    spacing: Tokens.settingsListGap
                    FormRow {
                        label: qsTr("Margin (line heights)")
                        first: true
                        NumberField {
                            value: dialog.lines
                            from: dialog.snap ? 1 : 0.25
                            to: dialog.maxLines
                            decimals: 2
                            onModified: value => dialog.setLines(value)
                        }
                    }
                    SwitchRow {
                        label: qsTr("Snap to whole lines")
                        last: true
                        checked: dialog.snap
                        onToggled: { dialog.snap = !dialog.snap; dialog.setLines(dialog.lines) }
                    }
                }
                Text {
                    width: parent.width
                    leftPadding: Tokens.formRowPaddingH
                    wrapMode: Text.Wrap
                    text: qsTr("Margin width in line heights")
                    color: Tokens.formSubtle
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.labelMediumSize
                }
            }
        }

        Row {
            anchors.right: parent.right
            spacing: Tokens.buttonSpacing
            DialogButton { text: qsTr("Cancel"); onClicked: dialog.close() }
            DialogButton { text: qsTr("OK"); onClicked: dialog.accept() }
        }
    }
}

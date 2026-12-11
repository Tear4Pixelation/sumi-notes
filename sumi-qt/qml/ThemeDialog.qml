import QtQuick
import QtQuick.Templates as T
import QtQuick.Window
import QtQuick.Effects
import Sumi

// Theme (the overflow menu; the ugui ThemeDialog, themedialog.cpp, COLORS_SPEC.md 6.4 and
//  docs/agent/themes.md): the shipped themes as tiles - each drawn by the core as strokes on that theme's own
//  paper (image://paper/theme/, the ugui gallery's SVG), never as chips - and four switches.  Dark paper
//  redraws every tile on the other side of the mirror.  The document's theme is the tile in
//  currentContainer (where you are), the one picked has the primary ring (the active item); with none
//  picked (a recipe that is none of the shipped themes) OK keeps the recipe.  OK is ThemeDialog::applyTheme:
//  restyled or not, one undo step, written to the document and as the global default.
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    property var names: []
    property int current: -1      // the document's theme when the dialog opened
    property int picked: -1
    property bool dark: false
    property bool applyPages: true
    property bool restyle: true   // on by default, at the user's request (themedialog.cpp)
    property bool offPalette: false

    function ask() {
        const state = canvas.themeState()
        if (state.names === undefined)
            return
        names = state.names
        current = state.current
        picked = state.current
        dark = state.dark
        offPalette = state.offPalette
        applyPages = true
        restyle = true
        open()
    }
    function accept() {
        canvas.applyTheme(picked, dark, applyPages, restyle, offPalette)
        close()
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    padding: Tokens.dialogPadding

    readonly property real tileWidth: Tokens.themeTileWidth + 2 * Tokens.themeTilePadding
    readonly property real galleryWidth: Tokens.themeColumns * tileWidth + (Tokens.themeColumns - 1) * Tokens.themeTileGap
    // a phone: as many columns as the dialog has room for
    readonly property int shownColumns: Math.max(1, Math.min(Tokens.themeColumns,
        Math.floor((availableWidth + Tokens.themeTileGap) / (tileWidth + Tokens.themeTileGap))))
    readonly property real naturalWidth: galleryWidth + Tokens.dialogPadding + Tokens.formColumnWidth + leftPadding + rightPadding
    readonly property real roomHeight: parent ? parent.height - 2 * Tokens.dialogWindowMargin : 0
    width: parent ? Math.min(parent.width - 2 * Tokens.dialogWindowMargin, naturalWidth) : naturalWidth
    implicitHeight: Math.min(roomHeight, contentItem.implicitHeight + topPadding + bottomPadding)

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
            id: titleLabel
            width: parent.width
            text: qsTr("Theme")
            color: Tokens.dialogTitle
            font.family: Tokens.titleFontFamily
            font.variableAxes: { "wght": Tokens.titleWeight }
            font.pixelSize: Tokens.dialogTitleSize
        }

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

                Grid {
                    width: dialog.shownColumns * dialog.tileWidth + (dialog.shownColumns - 1) * Tokens.themeTileGap
                    columns: dialog.shownColumns
                    spacing: Tokens.themeTileGap
                    Repeater {
                        model: dialog.names
                        ThemeTile {
                            required property string modelData
                            required property int index
                            name: modelData
                            themeIndex: index
                        }
                    }
                }

                Column {
                    width: Math.min(Tokens.formColumnWidth, body.width)
                    spacing: Tokens.settingsListGap
                    SwitchRow {
                        label: qsTr("Dark paper")
                        first: true
                        checked: dialog.dark
                        onToggled: dialog.dark = !dialog.dark
                    }
                    SwitchRow {
                        label: qsTr("Apply to pages")
                        checked: dialog.applyPages
                        onToggled: dialog.applyPages = !dialog.applyPages
                    }
                    SwitchRow {
                        label: qsTr("Restyle existing strokes")
                        checked: dialog.restyle
                        onToggled: dialog.restyle = !dialog.restyle
                    }
                    SwitchRow {
                        label: qsTr("Allow off-palette colors")
                        last: true
                        checked: dialog.offPalette
                        onToggled: dialog.offPalette = !dialog.offPalette
                    }
                }
            }
        }

        Row {
            id: buttons
            anchors.right: parent.right
            spacing: Tokens.buttonSpacing
            DialogButton { text: qsTr("Cancel"); onClicked: dialog.close() }
            DialogButton { text: qsTr("OK"); onClicked: dialog.accept() }
        }
    }

    // a theme: its strokes on its own paper, the name below
    component ThemeTile: Item {
        id: tile
        property string name: ""
        property int themeIndex: 0
        readonly property bool isCurrent: themeIndex === dialog.current
        readonly property bool isPicked: themeIndex === dialog.picked
        readonly property color contentColor: isCurrent ? Tokens.textOnThemeTileCurrent : Tokens.dialogTitle
        width: dialog.tileWidth
        height: Tokens.themeTilePadding + Tokens.themeTileHeight + Tokens.formCaptionGap + nameText.implicitHeight
            + Tokens.themeTilePadding

        Rectangle {
            anchors.fill: parent
            radius: Tokens.themeTileCorner
            color: tile.isCurrent ? Tokens.themeTileCurrent : "transparent"
        }
        Rectangle {
            anchors.fill: parent
            radius: Tokens.themeTileCorner
            color: tile.contentColor
            opacity: tileMouse.pressed ? Tokens.pressedStateOpacity : tileMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Image {
            id: preview
            x: Tokens.themeTilePadding
            y: Tokens.themeTilePadding
            width: Tokens.themeTileWidth
            height: Tokens.themeTileHeight
            sourceSize.width: Math.round(width * Screen.devicePixelRatio)
            sourceSize.height: Math.round(height * Screen.devicePixelRatio)
            source: dialog.visible ? "image://paper/theme/" + tile.themeIndex + "/" + (dialog.dark ? 1 : 0) + "/"
                + Tokens.themeTileWidth + "x" + Tokens.themeTileHeight : ""
            layer.enabled: true
            layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: previewMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
            }
        }
        Item {
            id: previewMask
            width: Tokens.themeTileWidth
            height: Tokens.themeTileHeight
            layer.enabled: true
            visible: false
            Rectangle {
                anchors.fill: parent
                radius: Tokens.themePreviewCorner
                color: "black"
            }
        }
        // the picked theme: a ring on the preview
        Rectangle {
            visible: tile.isPicked
            x: preview.x
            y: preview.y
            width: preview.width
            height: preview.height
            radius: Tokens.themePreviewCorner
            color: "transparent"
            border.width: Tokens.themeRingWidth
            border.color: Tokens.themeTileRing
        }
        Text {
            id: nameText
            x: Tokens.themeTilePadding
            y: preview.y + preview.height + Tokens.formCaptionGap
            width: Tokens.themeTileWidth
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: tile.name
            color: tile.contentColor
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: tile.isPicked ? Tokens.labelLargeWeight : Font.Normal
        }
        MouseArea {
            id: tileMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: dialog.picked = tile.themeIndex
        }
    }
}

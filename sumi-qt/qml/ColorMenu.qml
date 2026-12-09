import QtQuick
import QtQuick.Templates as T
import Sumi

// The pen's colour menu: Hiki's colour palette (select/ChoicePalette.kt) over the pen toolbar's colour routes
//  (pentoolbar.cpp).  Segments: the theme's colours as a grid (fillColorGrid's offer: the neutral, then each
//  family's base); "Custom colour…", which opens the Hue / Saturation / Lightness sliders with the colour
//  they give, the hex field as a stadium of its own and Cancel / Apply; and, editing a swatch, Insert Current
//  and Delete Swatch.  Three uses, as the ugui routes:
//  - "add": the row's "+" (addSwatchColor: appended, or the existing swatch picked; the pen takes it)
//  - "edit": the selected swatch tapped again, or any swatch right clicked / long pressed (setSwatchColor in
//    place; Delete Swatch keeps one, Insert Current is the ugui context menu's)
//  - "pen": the shapes row's lone swatch (createSingleSwatch: the pen's colour, no swatch added)
//  - "selection": the selection popup's colour (its createSingleSwatch: recolours the selection, through
//    setSelectionColor, which does nothing once the toolbar is back on the pen)
// Without a theme there is no grid, and the custom part opens at once (openPaletteGrid's fallback).
MenuPanel {
    id: menu

    required property SumiCanvas canvas
    property string mode: "add"
    property int swatchIndex: -1
    property color current: "transparent"   // ringed in the grid; the custom part starts from it

    property var themeColors: []
    property bool customOpen: false

    // under the toolbar holding `button`, at the button
    function openFor(toolbar, button, newMode, index) {
        mode = newMode
        swatchIndex = index === undefined ? -1 : index
        current = mode === "edit" && swatchIndex >= 0 && swatchIndex < canvas.swatches.length
            ? canvas.swatches[swatchIndex]
            : mode === "selection" && canvas.selection.color ? canvas.selection.color : canvas.penColor
        themeColors = canvas.themeColors()
        customOpen = themeColors.length === 0
        startCustom(current)
        openUnder(toolbar, button)
    }

    // the custom colour: hue, saturation and lightness, and the field's text
    property real hue: 0
    property real saturation: 0
    property real lightness: 0
    property bool typing: false
    readonly property color slidersColor: Qt.hsla(hue, saturation, lightness, 1)
    function isHex(text) { return /^#?[0-9a-fA-F]{6}$/.test(text.trim()) }
    readonly property bool typedValid: isHex(hexField.text)
    readonly property color applied: typedValid ? Qt.color(normalizedHex(hexField.text)) : slidersColor
    function normalizedHex(text) {
        const trimmed = text.trim().toLowerCase()
        return trimmed.startsWith("#") ? trimmed : "#" + trimmed
    }
    function hexOf(color) {
        const channel = value => ("0" + Math.round(value * 255).toString(16)).slice(-2)
        return "#" + channel(color.r) + channel(color.g) + channel(color.b)
    }
    function startCustom(color) {
        typing = true
        hue = Math.max(0, color.hslHue)
        saturation = Math.max(0, color.hslSaturation)
        lightness = Math.max(0, color.hslLightness)
        hexField.text = hexOf(color)
        typing = false
    }
    // a slider moved: the field follows (Hiki: the slider writes the field, a valid typed colour the slider)
    function slidersMoved() {
        if (!typing)
            hexField.text = hexOf(slidersColor)
    }
    onHueChanged: slidersMoved()
    onSaturationChanged: slidersMoved()
    onLightnessChanged: slidersMoved()

    function pick(rawColor, shownColor) {
        close()
        if (mode === "add")
            canvas.addSwatch(rawColor)
        else if (mode === "edit")
            canvas.setSwatch(swatchIndex, rawColor)
        else if (mode === "selection")
            canvas.setSelectionColor(shownColor)
        else
            canvas.pickPenColor(shownColor)
    }
    function applyCustom() {
        const color = applied
        pick(color, color)
    }

    readonly property string title: mode === "add" ? qsTr("Add a colour")
        : mode === "edit" ? qsTr("Edit swatch") : mode === "selection" ? qsTr("Selection colour") : qsTr("Pen colour")

    // the theme's colours
    MenuSegment {
        visible: menu.themeColors.length > 0
        first: true
        label: menu.title
        Flow {
            x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
            width: Tokens.colorGridColumns * Tokens.colorCellSize + (Tokens.colorGridColumns - 1) * Tokens.colorGridSpacing
            spacing: Tokens.colorGridSpacing
            bottomPadding: Tokens.menuGroupPadding
            Repeater {
                model: menu.themeColors
                ColorCell {
                    required property var modelData
                    required property int index
                    shown: modelData.shown
                    isCurrent: Qt.colorEqual(modelData.shown, menu.current)
                    onClicked: menu.pick(modelData.raw, modelData.shown)
                }
            }
        }
    }

    // Custom colour…, and while open the sliders
    MenuSegment {
        first: menu.themeColors.length === 0
        last: !menu.customOpen && menu.mode !== "edit"
        label: menu.themeColors.length === 0 ? menu.title : ""
        MenuCheckRow {
            width: parent.width
            text: qsTr("Custom colour…")
            icon: "ic_menu_add_color"
            trailingText: menu.hexOf(menu.current)
            highlighted: menu.customOpen
            menuTop: menu.themeColors.length === 0
            menuBottom: !menu.customOpen && menu.mode !== "edit"
            onClicked: menu.customOpen = !menu.customOpen
        }
        Column {
            visible: menu.customOpen
            x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
            width: parent.width - 2 * x
            Row {
                width: parent.width
                spacing: Tokens.colorSliderGap
                Column {
                    width: parent.width - Tokens.colorPreviewSize - Tokens.colorSliderGap
                    spacing: 0
                    LabeledSlider {
                        label: qsTr("H")
                        valueText: Math.round(menu.hue * 360) + "°"
                        value: menu.hue
                        stops: [0, 1/6, 2/6, 3/6, 4/6, 5/6, 1].map(stop => Qt.hsla(stop, 1, 0.5, 1))
                        onMoved: newValue => menu.hue = newValue
                    }
                    LabeledSlider {
                        label: qsTr("S")
                        valueText: Math.round(menu.saturation * 100) + "%"
                        value: menu.saturation
                        stops: [Qt.hsla(menu.hue, 0, menu.lightness, 1), Qt.hsla(menu.hue, 1, menu.lightness, 1)]
                        onMoved: newValue => menu.saturation = newValue
                    }
                    LabeledSlider {
                        label: qsTr("L")
                        valueText: Math.round(menu.lightness * 100) + "%"
                        value: menu.lightness
                        stops: [Qt.hsla(menu.hue, menu.saturation, 0, 1), Qt.hsla(menu.hue, menu.saturation, 0.5, 1),
                            Qt.hsla(menu.hue, menu.saturation, 1, 1)]
                        onMoved: newValue => menu.lightness = newValue
                    }
                }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Tokens.colorPreviewSize
                    height: Tokens.colorPreviewSize
                    radius: width / 2
                    color: menu.applied
                    border.width: 1
                    border.color: Tokens.colorCellOutline
                }
            }
        }
    }

    // the hex field: a segment of its own (Hiki's CustomHexField); Enter applies
    MenuFieldSegment {
        visible: menu.customOpen
        Icon {
            x: Tokens.menuSearchFieldIconInset
            anchors.verticalCenter: parent.verticalCenter
            name: "ic_menu_add_color"
            color: Tokens.menuSearchIcon
            size: Tokens.menuSearchFieldIconSize
        }
        T.TextField {
            id: hexField
            anchors.fill: parent
            leftPadding: Tokens.menuSearchFieldTextInset
            rightPadding: Tokens.menuSearchFieldIconInset
            verticalAlignment: TextInput.AlignVCenter
            color: Tokens.menuSearchText
            selectionColor: Tokens.selectedContainer
            selectedTextColor: Tokens.iconOnSelected
            font.family: Tokens.monoFontFamily
            font.pixelSize: Tokens.bodyLargeSize
            selectByMouse: true
            maximumLength: 7
            // typed (not written by the sliders, which run with `typing` set or without the focus here)
            onTextChanged: {
                if (menu.typing || !activeFocus || !menu.isHex(text))
                    return
                const typed = Qt.color(menu.normalizedHex(text))
                menu.typing = true
                if (typed.hslHue >= 0)
                    menu.hue = typed.hslHue
                menu.saturation = typed.hslSaturation
                menu.lightness = typed.hslLightness
                menu.typing = false
            }
            onAccepted: menu.applyCustom()
        }
    }

    // Cancel / Apply, at the end of their own segment
    MenuSegment {
        visible: menu.customOpen
        last: menu.mode !== "edit"
        Row {
            anchors.right: parent.right
            spacing: Tokens.menuItemGap
            ActionButton { text: qsTr("Cancel"); onClicked: menu.close() }
            ActionButton { text: qsTr("Apply"); filled: true; onClicked: menu.applyCustom() }
        }
    }

    // editing a swatch: the ugui context menu's Insert Current, and Delete Swatch (never the last one)
    MenuSegment {
        visible: menu.mode === "edit"
        last: true
        MenuCheckRow {
            width: parent.width
            text: qsTr("Insert Current")
            icon: "ic_menu_plus"
            enabled: !Qt.colorEqual(menu.canvas.penColor, menu.current)
            onClicked: { menu.close(); menu.canvas.insertCurrentSwatch(menu.swatchIndex) }
        }
        MenuCheckRow {
            width: parent.width
            text: qsTr("Delete Swatch")
            icon: "ic_menu_discard"
            danger: true
            menuBottom: true
            enabled: menu.canvas.swatches.length > 1
            onClicked: { menu.close(); menu.canvas.deleteSwatch(menu.swatchIndex) }
        }
    }

    // Hiki's Swatch: a 40 target, a 28 dot, round at rest and 10 corners hovered or current, the current one
    //  ringed
    component ColorCell: Item {
        id: cell
        property color shown
        property bool isCurrent: false
        signal clicked()
        width: Tokens.colorCellSize
        height: Tokens.colorCellSize
        readonly property real dotCorner: isCurrent || cellMouse.containsMouse ? Tokens.colorCellDotCorner : Tokens.colorCellDot / 2
        Rectangle {
            visible: cell.isCurrent
            anchors.centerIn: parent
            width: Tokens.colorCellDot + 2 * Tokens.colorCellRingInset
            height: width
            radius: cell.dotCorner + Tokens.colorCellRingInset
            color: "transparent"
            border.width: Tokens.swatchRingWidth
            border.color: Tokens.colorCellRing
        }
        Rectangle {
            anchors.centerIn: parent
            width: cell.isCurrent ? Tokens.colorCellDot - 2 * Tokens.colorCellRingInset : Tokens.colorCellDot
            height: width
            radius: cell.isCurrent ? cell.dotCorner - Tokens.colorCellRingInset : cell.dotCorner
            color: cell.shown
            border.width: 1
            border.color: Tokens.colorCellOutline
        }
        MouseArea {
            id: cellMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: cell.clicked()
        }
    }

    component LabeledSlider: Item {
        id: labeled
        property string label: ""
        property string valueText: ""
        property alias value: track.value
        property alias stops: track.stops
        signal moved(real value)
        width: parent ? parent.width : 0
        height: Tokens.colorSliderHandleHeight + Tokens.colorSliderGap
        Text {
            id: labelText
            width: Tokens.colorSliderLabelWidth / 2
            anchors.verticalCenter: parent.verticalCenter
            text: labeled.label
            color: Tokens.menuText
            opacity: Tokens.menuCaptionOpacity
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelMediumSize
            font.weight: Tokens.labelLargeWeight
        }
        ColorSlider {
            id: track
            anchors.left: labelText.right
            anchors.right: valueLabel.left
            anchors.rightMargin: Tokens.menuIconLabelGap
            anchors.verticalCenter: parent.verticalCenter
            onMoved: newValue => labeled.moved(newValue)
        }
        Text {
            id: valueLabel
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: Tokens.colorValueWidth
            horizontalAlignment: Text.AlignRight
            text: labeled.valueText
            color: Tokens.menuText
            opacity: Tokens.menuCaptionOpacity
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelMediumSize
        }
    }

    // Hiki's CustomHueActions: Cancel as text, Apply as an itemText pill
    component ActionButton: Item {
        id: action
        property string text: ""
        property bool filled: false
        signal clicked()
        implicitWidth: actionLabel.implicitWidth + 2 * Tokens.menuActionPaddingH
        implicitHeight: Tokens.menuActionHeight
        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: action.filled ? Tokens.menuActionFilled : "transparent"
        }
        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: action.filled ? Tokens.textOnMenuActionFilled : Tokens.menuText
            opacity: actionMouse.pressed ? Tokens.pressedStateOpacity : actionMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Text {
            id: actionLabel
            anchors.centerIn: parent
            text: action.text
            color: action.filled ? Tokens.textOnMenuActionFilled : Tokens.menuText
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
        MouseArea {
            id: actionMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: action.clicked()
        }
    }
}

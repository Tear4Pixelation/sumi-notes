import QtQuick
import QtQuick.Templates as T
import Sumi
import "SettingsCatalog.js" as Catalog

// One setting in a page's connected list (Hiki's settings row): headline 16/24 and supporting text 14/20,
//  the control at the end; at least 56 high, padding 8 x 16, corners 16 at the list's ends and 4 between.
// The control follows the pref: bool a switch (the whole row toggles it); 2 to 4 choices a connected button
//  group, below the texts when it does not fit beside them; more choices, and the page size, a menu field;
//  a number with a range a slider with its value and Reset; a string its value, edited in a dialog.
//  Rows that are not prefs: an action (the whole row) or text only.
// `matched` (the search found it) tints it; pulse() flashes it when a search result scrolls to it.
Item {
    id: row

    required property var entry
    required property SumiCanvas canvas
    required property SettingsDialog settings
    property bool first: false
    property bool last: false
    property bool matched: false

    readonly property var pref: entry.pref
    readonly property string control: {
        if (entry.kind !== "pref" && entry.kind !== "composite")
            return entry.kind
        if (pref.type === "pagesize")
            return "menu"
        if (pref.choices)
            return pref.choices.length <= 4 ? "choices" : "menu"
        if (pref.type === "bool")
            return "switch"
        if ((pref.type === "int" || pref.type === "float") && pref.min !== undefined && pref.max !== undefined)
            return "slider"
        return "text"
    }
    readonly property var value: {
        settings.revision  // re-read after any write
        if (entry.key === "inputDiagnostics")
            return canvas.inputDiagnostics
        if (entry.key === "haptics")
            return canvas.haptics
        if (entry.key === "scanFeedback")
            return canvas.scanFeedback
        if (entry.composite)
            return entry.composite.read(configAccess)
        if (!pref)
            return undefined
        const stored = canvas.prefValue(pref.name, pref.type)
        return entry.valueAlias && entry.valueAlias[String(stored)] !== undefined ? entry.valueAlias[String(stored)] : stored
    }
    // what a composite row reads and writes its keys through (SettingsCatalog.js, kind "composite")
    readonly property var configAccess: ({
        get: (name, type) => canvas.prefValue(name, type),
        set: (name, type, newValue) => canvas.setPref(name, type, newValue),
        defaultOf: name => canvas.prefDefault(name)
    })
    function write(newValue) {
        if (entry.composite) {
            entry.composite.write(newValue, configAccess)
            return
        }
        // the host's switch: kept in the core's config so it is on again from the next start
        if (entry.key === "haptics") {
            canvas.haptics = !!newValue
            canvas.setConfigInt("haptics", newValue ? 1 : 0)
            return
        }
        if (entry.key === "scanFeedback") {
            canvas.scanFeedback = !!newValue
            canvas.setConfigInt("scanFeedback", newValue ? 1 : 0)
            return
        }
        if (entry.key === "inputDiagnostics") {
            canvas.inputDiagnostics = !!newValue
            canvas.setConfigInt("inputDiagnostics", newValue ? 1 : 0)
            return
        }
        canvas.setPref(pref.name, pref.type, newValue)
    }

    // dimmed (38%, not interactive) while a pref it depends on is off, with which one in its supporting text
    readonly property var missing: {
        settings.revision
        const off = []
        for (const name of entry.requires || []) {
            const info = settings.prefInfo[name]
            if (!Number(canvas.prefValue(name, info.type)))
                off.push(Catalog.requireTitles[name] || info.title)
        }
        return off
    }
    readonly property bool available: missing.length === 0
    enabled: available
    readonly property string supportingText: {
        const needs = available ? "" : qsTr("Needs “%1”").arg(missing.join("”, “"))
        return [entry.description || "", needs].filter(text => text !== "").join("\n")
    }

    Component.onCompleted: settings.rowItems[entry.key] = row
    Component.onDestruction: if (settings.rowItems[entry.key] === row) delete settings.rowItems[entry.key]

    function pulse() { pulseAnimation.restart() }

    // a choice's value as the core stores it: compared loosely, the core hands back ints and strings
    function choiceIndex() {
        const choices = pref.choices || []
        for (let i = 0; i < choices.length; ++i)
            if (String(choices[i].value) === String(value))
                return i
        return -1
    }
    readonly property string menuValueText: {
        if (control !== "menu")
            return ""
        if (pref.type === "pagesize") {
            const match = pageSizeMatch()
            return match ? match.label : qsTr("Custom (%1 × %2)").arg(value.width).arg(value.height)
        }
        const index = choiceIndex()
        return index >= 0 ? pref.choices[index].label : qsTr("Other (%1)").arg(value)
    }
    function pageSizeMatch() {
        for (const size of canvas.pageSizes())
            if (Math.abs(size.width - value.width) <= 1 && Math.abs(size.height - value.height) <= 1)
                return size
        return null
    }
    function openMenu() {
        let entries
        if (pref.type === "pagesize") {
            const current = pageSizeMatch()
            entries = canvas.pageSizes().map(size => ({ text: size.label,
                checked: !!current && current.label === size.label,
                onTriggered: () => row.write({ width: size.width, height: size.height }) }))
        } else {
            const index = choiceIndex()
            entries = pref.choices.map((choice, i) => ({ text: choice.label, checked: i === index,
                onTriggered: () => row.write(choice.value) }))
        }
        settings.openChoiceMenu(menuField, entries)
    }

    function activate() {
        if (control === "switch")
            write(!value)
        else if (control === "menu")
            openMenu()
        else if (control === "text")
            settings.textDialog.ask(entry.title, value, qsTr("Save"), text => row.write(text))
        // both cannot be undone, so they ask first (the ugui buttons acted on one tap)
        else if (entry.key === "resetPrefs")
            settings.confirmDialog.ask(canvas.translate("Reset Preferences"),
                qsTr("Every preference goes back to its default. This cannot be undone."),
                qsTr("Reset"), true, () => canvas.resetPrefs())
        else if (entry.key === "clearDocPrefs")
            settings.confirmDialog.ask(qsTr("Clear Document Settings"),
                qsTr("The settings stored in this document go back to the app's, its theme, cover and tags included. This cannot be undone."),
                qsTr("Clear"), true, () => canvas.clearDocPrefs())
        else if (entry.key === "help") {
            settings.close()
            canvas.openHelp()
        }
        else if (entry.key === "configEdit")
            askConfigKey(qsTr("Config key"), "")
    }
    // the ugui dialog's Config Edit as two questions: the key, then its value (shown first as it is now)
    function askConfigKey(title, initial) {
        settings.textDialog.ask(title, initial, qsTr("Next"), key => {
            const current = canvas.configValueText(key)
            if (current === undefined)
                Qt.callLater(() => askConfigKey(qsTr("No setting named “%1”").arg(key), key))
            else
                Qt.callLater(() => settings.textDialog.ask(key, current, qsTr("Save"),
                    value => canvas.setConfigValue(key, value)))
        })
    }

    readonly property bool clickable: control === "switch" || control === "menu" || control === "text"
        || control === "action"

    // the control goes below the texts when it would leave them too little room beside it
    readonly property real availableWidth: width - 2 * Tokens.settingRowPaddingH
    // A slider also goes below a long description, which beside it would wrap into a tall narrow column
    readonly property bool controlBelow: trailing.implicitWidth > availableWidth - Tokens.settingTextMinWidth - Tokens.settingRowGap
        || (control === "slider" && supportingText.length > Tokens.settingLongTextChars)

    implicitHeight: Math.max(Tokens.settingRowMinHeight, content.height + 2 * Tokens.settingRowPaddingV)

    readonly property real topCorner: first ? Tokens.settingsListOuterCorner : Tokens.settingsListInnerCorner
    readonly property real bottomCorner: last ? Tokens.settingsListOuterCorner : Tokens.settingsListInnerCorner
    readonly property color textColor: matched ? Tokens.textOnSettingsMatch
        : entry.danger ? Tokens.settingsDanger : Tokens.settingsText
    readonly property color subtleColor: matched ? Tokens.textOnSettingsMatch : Tokens.settingsSubtle

    Rectangle {
        id: background
        anchors.fill: parent
        topLeftRadius: row.topCorner
        topRightRadius: row.topCorner
        bottomLeftRadius: row.bottomCorner
        bottomRightRadius: row.bottomCorner
        color: row.matched ? Tokens.settingsMatch : Tokens.settingsItem
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
    }
    // state layer, and the search pulse
    Rectangle {
        anchors.fill: parent
        topLeftRadius: row.topCorner
        topRightRadius: row.topCorner
        bottomLeftRadius: row.bottomCorner
        bottomRightRadius: row.bottomCorner
        color: row.textColor
        opacity: !row.clickable ? 0 : rowMouse.pressed ? Tokens.pressedStateOpacity
            : rowMouse.containsMouse ? Tokens.hoverStateOpacity : 0
    }
    Rectangle {
        id: pulseLayer
        anchors.fill: parent
        topLeftRadius: row.topCorner
        topRightRadius: row.topCorner
        bottomLeftRadius: row.bottomCorner
        bottomRightRadius: row.bottomCorner
        color: row.textColor
        opacity: 0
        SequentialAnimation {
            id: pulseAnimation
            NumberAnimation { target: pulseLayer; property: "opacity"; to: Tokens.matchPulseOpacity; duration: Tokens.matchPulseMs / 4 }
            NumberAnimation { target: pulseLayer; property: "opacity"; to: 0; duration: Tokens.matchPulseMs * 3 / 4 }
        }
    }

    MouseArea {
        id: rowMouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: row.clickable
        onClicked: row.activate()
    }

    Column {
        id: content
        x: Tokens.settingRowPaddingH
        width: row.availableWidth
        anchors.verticalCenter: parent.verticalCenter
        spacing: Tokens.settingRowPaddingV

        Item {
            width: parent.width
            height: Math.max(texts.height, row.controlBelow ? 0 : trailing.height)

            Column {
                id: texts
                opacity: row.available ? 1 : Tokens.disabledContentOpacity
                width: parent.width - (row.controlBelow ? 0 : trailing.width + Tokens.settingRowGap)
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    width: parent.width
                    text: Catalog.highlight(row.entry.title, row.settings.words)
                    textFormat: Text.RichText
                    color: row.textColor
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.settingHeadlineSize
                    lineHeight: Tokens.settingHeadlineLineHeight
                    lineHeightMode: Text.FixedHeight
                    wrapMode: Text.Wrap
                }
                Text {
                    width: parent.width
                    visible: text !== ""
                    text: Catalog.highlight(row.supportingText, row.settings.words).replace(/\n/g, "<br>")
                    textFormat: Text.RichText
                    color: row.subtleColor
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.settingSupportingSize
                    lineHeight: Tokens.settingSupportingLineHeight
                    lineHeightMode: Text.FixedHeight
                    wrapMode: Text.Wrap
                }
            }

            Item {
                id: besideSlot
                visible: !row.controlBelow
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: trailing.width
                height: trailing.height
            }
        }

        Item {
            id: belowSlot
            visible: row.controlBelow
            width: parent.width
            height: row.controlBelow ? trailing.height : 0
        }
    }

    // the control, moved between the two slots
    Item {
        id: trailing
        parent: row.controlBelow ? belowSlot : besideSlot
        enabled: row.available
        // the switch has disabled colors of its own
        opacity: row.available || row.control === "switch" ? 1 : Tokens.disabledContentOpacity
        implicitWidth: controlLoader.item ? controlLoader.item.implicitWidth : 0
        width: row.controlBelow ? (row.control === "slider" ? belowSlot.width : implicitWidth) : implicitWidth
        height: controlLoader.item ? controlLoader.item.implicitHeight : 0

        Loader {
            id: controlLoader
            anchors.fill: parent
            sourceComponent: row.control === "switch" ? switchControl
                : row.control === "choices" ? choicesControl
                : row.control === "menu" ? menuControl
                : row.control === "slider" ? sliderControl
                : row.control === "text" ? textControl
                : row.control === "action" ? actionControl
                : null
        }
    }

    // menuField: what a menu opens below (the menu control, or the row when it has none)
    property Item menuField: controlLoader.item || row

    Component {
        id: switchControl
        SettingSwitch {
            checked: !!row.value
            color: row.matched ? Tokens.textOnSettingsMatch : Tokens.settingsControl
            handleColor: row.matched ? Tokens.settingsMatch : Tokens.textOnSettingsControl
            handleActiveColor: row.matched ? Tokens.settingsMatch : Tokens.settingsHandleActive
            onToggled: row.write(!row.value)
        }
    }

    Component {
        id: choicesControl
        Row {
            spacing: Tokens.settingsListGap
            Repeater {
                model: row.pref.choices
                ChoiceButton {
                    required property var modelData
                    required property int index
                    text: modelData.label
                    selected: index === row.choiceIndex()
                    first: index === 0
                    last: index === row.pref.choices.length - 1
                    onClicked: row.write(modelData.value)
                }
            }
        }
    }

    Component {
        id: menuControl
        Row {
            spacing: Tokens.buttonSpacing
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: row.menuValueText
                color: row.subtleColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.settingSupportingSize
            }
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "chevron_down"
                color: row.subtleColor
                size: Tokens.iconSize
            }
        }
    }

    Component {
        id: textControl
        Row {
            spacing: Tokens.buttonSpacing
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, row.availableWidth / 2 - Tokens.iconSize)
                text: row.value || qsTr("Not set")
                color: row.subtleColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.settingSupportingSize
                elide: Text.ElideMiddle
            }
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "ic_menu_editbox"
                color: row.subtleColor
                size: Tokens.iconSize
            }
        }
    }

    Component {
        id: actionControl
        Icon {
            name: "chevron_right"
            color: row.textColor
            size: Tokens.iconSize
        }
    }

    Component {
        id: sliderControl
        Row {
            id: sliderRow
            spacing: Tokens.settingRowGap
            readonly property real defaultValue: {
                const fallback = row.canvas.prefDefault(row.pref.name)
                return fallback === undefined ? NaN : fallback
            }
            readonly property bool atDefault: isNaN(defaultValue) || Math.abs(row.value - defaultValue) < 1e-6

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: sliderRow.formatValue(slider.pressed ? slider.value : row.value)
                color: row.subtleColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.settingSupportingSize
                horizontalAlignment: Text.AlignRight
                width: Math.max(implicitWidth, 40)
            }
            function formatValue(number) {
                const step = row.pref.step || 1
                const decimals = step >= 1 ? 0 : Math.min(3, Math.ceil(-Math.log10(step) - 1e-9))
                return Number(number).toFixed(decimals)
            }

            T.Slider {
                id: slider
                anchors.verticalCenter: parent.verticalCenter
                width: row.controlBelow ? sliderRow.parent.width - x - resetButton.width - sliderRow.spacing
                    : Tokens.sliderWidth
                height: Tokens.sliderHandleHeight
                from: row.pref.min
                to: row.pref.max
                stepSize: row.pref.step || 1
                snapMode: T.Slider.SnapAlways
                value: row.value
                // applied when let go: every write reloads the config, too much to do while dragging
                onPressedChanged: if (!pressed && value !== row.value) row.write(value)
                onMoved: if (!pressed) row.write(value)  // the keyboard

                background: Item {
                    x: slider.leftPadding
                    width: slider.availableWidth
                    height: slider.height
                    readonly property real handleX: slider.visualPosition * width
                    readonly property real gap: Tokens.sliderHandleWidth + 4
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(0, parent.handleX - parent.gap / 2)
                        height: Tokens.sliderTrackHeight
                        radius: height / 2
                        color: row.matched ? Tokens.textOnSettingsMatch : Tokens.settingsControl
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        x: parent.handleX + parent.gap / 2
                        width: Math.max(0, parent.width - x)
                        height: Tokens.sliderTrackHeight
                        radius: height / 2
                        color: Tokens.settingsSliderInactive
                    }
                }
                handle: Rectangle {
                    x: slider.leftPadding + slider.visualPosition * slider.availableWidth - width / 2
                    anchors.verticalCenter: parent.verticalCenter
                    width: slider.pressed ? Tokens.sliderHandleWidth / 2 : Tokens.sliderHandleWidth
                    height: Tokens.sliderHandleHeight
                    radius: width / 2
                    color: row.matched ? Tokens.textOnSettingsMatch : Tokens.settingsControl
                }
            }

            ResetButton {
                id: resetButton
                anchors.verticalCenter: parent.verticalCenter
                enabled: !sliderRow.atDefault
                onClicked: row.write(sliderRow.defaultValue)
            }
        }
    }

    // a connected button group's button: 40 high, selected a full pill in secondary
    component ChoiceButton: Item {
        id: choice
        property string text: ""
        property bool selected: false
        property bool first: false
        property bool last: false
        signal clicked()
        implicitWidth: choiceLabel.implicitWidth + 2 * Tokens.choicePaddingH
        implicitHeight: Tokens.choiceHeight
        readonly property real outer: height / 2
        readonly property real startCorner: selected || first ? outer : Tokens.choiceInnerCorner
        readonly property real endCorner: selected || last ? outer : Tokens.choiceInnerCorner
        readonly property color contentColor: selected ? Tokens.textOnSettingsChoiceSelected : Tokens.textOnSettingsChoice

        Rectangle {
            anchors.fill: parent
            topLeftRadius: choice.startCorner
            bottomLeftRadius: choice.startCorner
            topRightRadius: choice.endCorner
            bottomRightRadius: choice.endCorner
            color: choice.selected ? Tokens.settingsChoiceSelected : Tokens.settingsChoice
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
            id: choiceLabel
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

    // Reset beside a slider: a text button, disabled at the default
    component ResetButton: Item {
        id: reset
        signal clicked()
        implicitWidth: resetLabel.implicitWidth + 2 * Tokens.textButtonPaddingH
        implicitHeight: Tokens.textButtonHeight
        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: Tokens.dialogAction
            opacity: resetMouse.pressed ? Tokens.pressedStateOpacity : resetMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Text {
            id: resetLabel
            anchors.centerIn: parent
            text: qsTr("Reset")
            color: !reset.enabled ? Tokens.disabledButtonLabel
                : row.matched ? Tokens.textOnSettingsMatch : Tokens.dialogAction
            opacity: reset.enabled ? 1 : Tokens.disabledContentOpacity
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
        MouseArea {
            id: resetMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: reset.enabled
            onClicked: reset.clicked()
        }
    }
}

import QtQuick
import Sumi
import "SettingsCatalog.js" as Catalog

// A tool's settings behind its options row's More button (eraser, select, shapes, insert space): the Settings
//  rows that belong to that tool, so they are one tap from where they matter (Settings restructure,
//  docs/agent/qt-spike.md "Settings").  Each key is a catalog setting: a bool pref or a switch composite is a
//  check row, a composite with choices a connected button group.  They write exactly what Settings writes
//  (canvas.setPref through the catalog), and the last row opens the tool's Settings page.
MenuPanel {
    id: menu

    required property SumiCanvas canvas
    property var keys: []
    property string pageId: ""
    signal settingsRequested(string pageId)

    // re-read after any write, here or in Settings
    property int revision: 0
    Connections {
        target: menu.canvas
        function onPrefsChanged() { menu.revision++ }
    }

    readonly property var configAccess: ({
        get: (name, type) => canvas.prefValue(name, type),
        set: (name, type, newValue) => canvas.setPref(name, type, newValue),
        defaultOf: name => canvas.prefDefault(name)
    })

    // the core's prefs by name, read when the menu opens (titles are translated there)
    property var prefInfo: ({})
    function openFor(toolbar, button, settingKeys, settingsPage) {
        const prefs = {}
        for (const pref of canvas.preferences())
            prefs[pref.name] = pref
        prefInfo = prefs
        keys = settingKeys
        pageId = settingsPage
        openUnder(toolbar, button)
    }

    // [{key, title, choices (or null for a switch), read(), write(value)}], the ones this platform has
    readonly property var entries: {
        const built = []
        for (const key of keys) {
            const info = Catalog.settings[key] || {}
            if (info.kind === "composite") {
                built.push({ key: key, title: info.title, choices: info.choices || null,
                    read: () => info.read(configAccess), write: value => info.write(value, configAccess) })
                continue
            }
            const pref = prefInfo[key]
            if (pref && pref.type === "bool")
                built.push({ key: key, title: pref.title, choices: null,
                    read: () => !!canvas.prefValue(key, "bool"), write: value => canvas.setPref(key, "bool", value) })
        }
        return built
    }

    Repeater {
        model: menu.entries
        MenuSegment {
            id: segment
            required property var modelData
            required property int index
            first: index === 0
            label: modelData.choices ? modelData.title : ""
            readonly property var current: menu.revision >= 0 ? segment.modelData.read() : undefined

            Row {
                visible: !!segment.modelData.choices
                x: Tokens.menuPanelPadding - Tokens.menuGroupPadding
                width: parent.width - 2 * x
                spacing: Tokens.segmentGap
                bottomPadding: Tokens.menuGroupPadding
                Repeater {
                    model: segment.modelData.choices || []
                    MenuChoiceButton {
                        required property var modelData
                        required property int index
                        readonly property int count: (segment.modelData.choices || []).length
                        width: implicitWidth  // sized by its text: the row then sets the menu's width (equal shares overflowed)
                        text: modelData.label
                        selected: String(segment.current) === String(modelData.value)
                        first: index === 0
                        last: index === count - 1
                        onClicked: segment.modelData.write(modelData.value)
                    }
                }
            }
            MenuCheckRow {
                visible: !segment.modelData.choices
                width: parent.width
                text: segment.modelData.title
                checkable: true
                checked: !!segment.current
                menuTop: segment.first
                onClicked: segment.modelData.write(!segment.current)
            }
        }
    }

    MenuSegment {
        last: true
        MenuCheckRow {
            width: parent.width
            text: qsTr("All settings…")
            icon: "ic_menu_settings2"
            menuTop: menu.entries.length === 0
            menuBottom: true
            onClicked: { menu.close(); menu.settingsRequested(menu.pageId) }
        }
    }
}

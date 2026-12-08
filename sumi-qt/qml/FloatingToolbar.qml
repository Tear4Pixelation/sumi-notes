import QtQuick
import Sumi

// The canvas toolbar, as Hiki's formatting bar: separate M3 Expressive floating toolbars joined like a split
//  button - Pan and the eight tools beside History - and, while open, the quick settings of the tool in hand
//  stacked under both (the segmentation then runs vertically as well).  It sits at the top, below the top
//  bar, as the ugui toolbar does.
// The tools are the core's actions (checked = the tool in hand).  Tapping the tool in hand again opens or
//  closes its quick settings, as it opens its options row in the ugui app; while they are open they follow
//  the tool, whoever changes it (ugui's updateMode: "an options row left open follows a mode change").
Item {
    id: toolbar
    required property SumiCanvas canvas

    property bool quickSettingsOpen: true   // shown by default, hidden by choice (user 2026-12-08)
    signal settingsRequested(string pageId)  // the pen's "Pen settings…": a page of the Settings dialog

    readonly property var tools: [
        { action: "actionPan", icon: "ic_menu_pan", mode: "" },
        { action: "actionDraw", icon: "ic_menu_draw", mode: "stroke" },
        { action: "actionErase", icon: "ic_menu_erase", mode: "erase" },
        { action: "actionHighlight", icon: "ic_menu_highlight", mode: "stroke" },
        { action: "actionSelect", icon: "ic_menu_select_tool", mode: "select" },
        { action: "actionShapes", icon: "ic_menu_shapes", mode: "shapes" },
        { action: "actionEphemeral", icon: "ic_menu_ephemeral", mode: "stroke" },
        { action: "actionTape", icon: "ic_menu_tape", mode: "stroke" },
        { action: "actionInsert_Space", icon: "ic_menu_insert_space", mode: "insertSpace" }
    ]
    // the options of the tool in hand, "" when it has none (or no tool is shown checked); read again
    //  whenever the core's state changes
    property string mode: ""
    function readMode() {
        for (const tool of tools) {
            if (canvas.isChecked(tool.action))
                return tool.mode
        }
        return ""
    }
    Connections {
        target: toolbar.canvas
        function onUiChanged() { toolbar.mode = toolbar.readMode() }
        // the choice to hide them is kept (Qt-only config key quickSettingsShown)
        function onReadyChanged() {
            if (toolbar.canvas.ready)
                toolbar.quickSettingsOpen = toolbar.canvas.configInt("quickSettingsShown", 1) !== 0
        }
    }
    onQuickSettingsOpenChanged: if (canvas.ready) canvas.setConfigInt("quickSettingsShown", quickSettingsOpen ? 1 : 0)
    readonly property bool quickSettingsShown: quickSettingsOpen && mode !== "" && !historyPanel.open

    // the bar's width, so the bar stays centred where the toolbar is placed; quick settings wider than the
    //  bar (a long swatch row) reach out on both sides of it
    implicitWidth: bar.width
    implicitHeight: column.height

    function pickTool(tool) {
        if (canvas.isChecked(tool.action))
            quickSettingsOpen = !quickSettingsOpen
        else
            canvas.trigger(tool.action)
    }

    component HistoryButton: BarButton {
        tracksPress: true
        property point lastScenePos
        onPressStarted: (secondary, scenePos) => {
            lastScenePos = scenePos
            if (secondary)
                historyPanel.begin(scenePos, true)
        }
        onPressMoved: scenePos => {
            lastScenePos = scenePos
            if (pressDragging)
                historyPanel.begin(scenePos, false)
            historyPanel.move(scenePos)
        }
        onPressHeld: historyPanel.begin(lastScenePos, false)
        onPressEnded: historyPanel.end()
    }

    Column {
        id: column
        spacing: Tokens.segmentGap

        Row {
            id: bar
            spacing: Tokens.segmentGap

            ToolbarSegment {
                joinRight: true
                joinBottom: toolbar.quickSettingsShown || historyPanel.open

                Repeater {
                    model: toolbar.tools
                    BarButton {
                        required property var modelData
                        icon: modelData.icon
                        selected: toolAction.checked
                        onClicked: toolbar.pickTool(modelData)
                        CoreAction { id: toolAction; canvas: toolbar.canvas; name: modelData.action }
                    }
                }
            }

            ToolbarSegment {
                joinLeft: true
                joinBottom: toolbar.quickSettingsShown || historyPanel.open

                // a tap is one undo or redo; a drag or a long press opens the History panel for the rest
                //  of the press, a right press opens it on Select recent (ugui's History button)
                HistoryButton {
                    icon: "ic_menu_undo"
                    enabled: undoAction.enabled
                    onClicked: undoAction.trigger()
                }
                HistoryButton {
                    icon: "ic_menu_redo"
                    enabled: redoAction.enabled
                    onClicked: redoAction.trigger()
                }
                CoreAction { id: undoAction; canvas: toolbar.canvas; name: "actionUndo" }
                CoreAction { id: redoAction; canvas: toolbar.canvas; name: "actionRedo" }
            }
        }

        OptionsRow {
            id: quickSettings
            canvas: toolbar.canvas
            mode: toolbar.mode
            onSettingsRequested: pageId => toolbar.settingsRequested(pageId)
            joinTop: true
            minimumWidth: bar.width
            // as wide as the bar, and centred under it when wider
            x: (bar.width - width) / 2
            opacity: toolbar.quickSettingsShown ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
        }
    }

    // stacked under the bar where the quick settings were, for as long as the press on Undo / Redo lasts
    HistoryPanel {
        id: historyPanel
        canvas: toolbar.canvas
        minimumWidth: bar.width
        y: bar.height + Tokens.segmentGap
    }
}

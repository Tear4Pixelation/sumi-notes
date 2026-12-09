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
        // Select Pages (MODE_PAGESEL) is on the select tool's row: the row stays, showing it on, so a tap there
        //  turns it off again
        if (canvas.isChecked("actionSelect_Pages"))
            return "select"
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

    // the toolbar stack is one width: the wider of the tool row and the row below it (the quick settings;
    //  the History panel is the tool row's own width).  The narrower row grows to it, its items kept
    //  centred (extra room on both outer sides), and the width follows the row below with the spatial
    //  spring, so a tool change never jumps.
    readonly property real barNaturalWidth: toolsSegment.naturalWidth + Tokens.segmentGap + historySegment.naturalWidth
    readonly property real stackTargetWidth: Math.max(barNaturalWidth,
        quickSettingsShown ? quickSettings.naturalWidth : 0)
    property real stackWidth: barNaturalWidth
    onStackTargetWidthChanged: stackWidth = stackTargetWidth
    Behavior on stackWidth { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
    readonly property real stackExtra: Math.max(0, stackWidth - barNaturalWidth)
    implicitWidth: stackWidth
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
                id: toolsSegment
                extraLeft: toolbar.stackExtra / 2
                joinRight: true
                joinBottom: toolbar.quickSettingsShown || historyPanel.open

                Repeater {
                    model: toolbar.tools
                    BarButton {
                        required property var modelData
                        icon: modelData.icon
                        selected: toolAction.checked
                        tooltip: toolAction.tooltip
                        shortcut: toolAction.shortcut
                        onClicked: toolbar.pickTool(modelData)
                        CoreAction { id: toolAction; canvas: toolbar.canvas; name: modelData.action }
                    }
                }
            }

            ToolbarSegment {
                id: historySegment
                extraRight: toolbar.stackExtra / 2
                joinLeft: true
                joinBottom: toolbar.quickSettingsShown || historyPanel.open

                // a tap is one undo or redo; a drag or a long press opens the History panel for the rest
                //  of the press, a right press opens it on Select recent (ugui's History button)
                HistoryButton {
                    id: undoButton
                    icon: "ic_menu_undo"
                    tooltip: undoAction.tooltip
                    shortcut: undoAction.shortcut
                    enabled: undoAction.enabled
                    onClicked: undoAction.trigger()
                }
                HistoryButton {
                    icon: "ic_menu_redo"
                    tooltip: redoAction.tooltip
                    shortcut: redoAction.shortcut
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
            // as wide as the bar, which is as wide as this row when that is the wider
            minimumWidth: toolbar.stackWidth
            width: toolbar.stackWidth   // follows the spring, not the content, so the two rows stay equal while it runs
            opacity: toolbar.quickSettingsShown ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
        }
    }

    // stacked under the bar where the quick settings were, for as long as the press on Undo / Redo lasts
    HistoryPanel {
        id: historyPanel
        canvas: toolbar.canvas
        minimumWidth: toolbar.barNaturalWidth
        x: (toolbar.stackWidth - width) / 2
        y: bar.height + Tokens.segmentGap
        onOpenChanged: if (open) historyTip.shown = false
    }

    // ugui's unprompted History tip (MainWindow, historyTip): an arrow popup on the History button, put up
    //  the moment there is something to undo - on a blank document it would point at a disabled button -
    //  once per session, only while historyHintDone is 0 (shared with ugui; the panel's first landed step
    //  sets it, HistoryPanel), and taken down as soon as the panel opens (the panel's own hint takes over).
    //  Here an M3 rich tooltip under Undo, below the quick settings when they show; a tap on it, or the next
    //  press on the page, dismisses it.  ugui's text, translated by the core: tap undoes, a press held then
    //  dragged sideways scrubs, up and down switches lanes - all true of the Qt Undo / Redo buttons too.
    property bool historyTipUsed: false   // shown this session (ugui: historyTipShown)
    Connections {
        target: undoAction
        function onStateChanged() {
            if (toolbar.historyTipUsed || !undoAction.enabled || !toolbar.canvas.ready
                    || toolbar.canvas.configInt("historyHintDone", 0) !== 0)
                return
            toolbar.historyTipUsed = true
            historyTip.shown = true
            // the press that started the first stroke enables Undo already and reports itself right after: it
            //  must not take the tip down again, so presses count from the next event on
            toolbar.historyTipArmed = false
            Qt.callLater(() => toolbar.historyTipArmed = true)
        }
    }
    // the next press on the page puts it away: an M3 persistent tooltip goes on a tap outside it.  ugui's arrow
    //  popup stayed until the panel was used, which here left the card over the page for the whole session
    //  (seen live: it covered the writing under the toolbar)
    property bool historyTipArmed: false
    Connections {
        target: toolbar.canvas
        enabled: historyTip.shown && toolbar.historyTipArmed
        function onCanvasPressed() { historyTip.shown = false }
    }
    RichTooltip {
        id: historyTip
        anchorItem: undoButton
        // the row's Help popup opens over the same place
        suppressed: quickSettings.helpOpen
        // under the quick settings when they show, so the tip never covers them
        anchorExtraHeight: toolbar.quickSettingsShown ? quickSettings.height + Tokens.segmentGap : 0
        placementKey: [toolbar.x, toolbar.y, toolbar.stackWidth, toolbar.parent ? toolbar.parent.width : 0]
        subhead: toolbar.canvas.translate("History")
        text: toolbar.canvas.translate("Tap to undo. Press and hold, then drag sideways to move "
            + "through history, or up and down to switch between Undo / Redo and Select recent.")
        onDismissed: shown = false
    }
}

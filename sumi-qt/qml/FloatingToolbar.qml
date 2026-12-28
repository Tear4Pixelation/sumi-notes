import QtQuick
import Sumi

// The canvas toolbar, as Hiki's formatting bar: separate M3 Expressive floating toolbars joined like a split
//  button - Pan and the eight tools beside History - and, while open, the quick settings of the tool in hand
//  stacked under both (the segmentation then runs vertically as well).  It sits at the top, below the top
//  bar, as the ugui toolbar does.
// The tools are the core's actions (checked = the tool in hand).  Tapping the tool in hand again opens or
//  closes its quick settings, as it opens its options row in the ugui app; while they are open they follow
//  the tool, whoever changes it (ugui's updateMode: "an options row left open follows a mode change").
// The tools collapse to the room there is (availableWidth, any width): they stay on the bar in priority order
//  while they fit, the rest go into one overflow button ("… ^") whose icon is the tool in hand when that is a
//  collapsed one (user decision 2026-12-11, docs/agent/qt-spike.md "Phone layout").  On a phone (`compact`)
//  Undo / Redo move to the navigation bar, the quick settings become a swatch and a menu, and the bar is as
//  wide as fillWidth, joined to the toolbars either side of it.
Item {
    id: toolbar
    required property SumiCanvas canvas

    property bool quickSettingsOpen: true   // shown by default, hidden by choice (user 2026-12-08)
    signal settingsRequested(string pageId)  // the pen's "Pen settings…": a page of the Settings dialog

    // the phone layout (Main.qml's compact)
    property bool compact: false
    // the most the tool row may take; tools that do not fit collapse into the overflow
    property real availableWidth: Number.POSITIVE_INFINITY
    // compact: the width the tool row is stretched to (0: its natural width)
    property real fillWidth: 0
    readonly property bool historyShown: !compact
    // where the History tip points on a phone: the navigation bar's Undo (Main.qml); else this bar's
    property Item compactUndoAnchor: null
    // the History panel Undo / Redo open; on a phone the navigation bar's, stacked above it
    readonly property alias historyPanel: historyPanel

    // priority: the most kept first; Pan and Pen are equal (user decision 2026-12-11).  The bar keeps its
    //  order, a collapsed tool leaves its place
    readonly property var tools: [
        { action: "actionPan", icon: "ic_menu_pan", mode: "", priority: 0 },
        { action: "actionDraw", icon: "ic_menu_draw", mode: "stroke", priority: 0 },
        { action: "actionErase", icon: "ic_menu_erase", mode: "erase", priority: 2 },
        { action: "actionHighlight", icon: "ic_menu_highlight", mode: "stroke", priority: 5 },
        { action: "actionSelect", icon: "ic_menu_select_tool", mode: "select", priority: 3 },
        { action: "actionShapes", icon: "ic_menu_shapes", mode: "shapes", priority: 6 },
        { action: "actionEphemeral", icon: "ic_menu_ephemeral", mode: "stroke", priority: 8 },
        { action: "actionTape", icon: "ic_menu_tape", mode: "stroke", priority: 7 },
        { action: "actionInsert_Space", icon: "ic_menu_insert_space", mode: "insertSpace", priority: 4 }
    ]
    // never fewer than Pan and Pen on the bar
    readonly property int minimumShownTools: 2
    readonly property real historyRoom: historyShown ? Tokens.toolbarWidthFor(2) + Tokens.segmentGap : 0
    // how many tools stay on the bar: all when they fit, else as many as fit beside the overflow button.
    //  Counted from the tokens, not the live widths: a pressed button's spring must not collapse a tool
    readonly property int shownToolCount: {
        const room = availableWidth - historyRoom
        if (Tokens.toolbarWidthFor(tools.length) <= room)
            return tools.length
        for (let count = tools.length - 1; count > minimumShownTools; --count) {
            if (Tokens.toolbarWidthFor(count, Tokens.overflowButtonWidth) <= room)
                return count
        }
        return minimumShownTools
    }
    readonly property var shownActions: {
        const ranked = tools.slice().sort((first, second) => first.priority - second.priority)
        return ranked.slice(0, shownToolCount).map(tool => tool.action)
    }
    readonly property var collapsedTools: tools.filter(tool => !shownActions.includes(tool.action))

    // the options of the tool in hand, "" when it has none (or no tool is shown checked); read again
    //  whenever the core's state changes
    property string mode: ""
    property string toolInHand: ""   // its action, "" when none is checked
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
    function readToolInHand() {
        for (const tool of tools) {
            if (canvas.isChecked(tool.action))
                return tool.action
        }
        return ""
    }
    readonly property var collapsedToolInHand: collapsedTools.find(tool => tool.action === toolInHand) || null
    Connections {
        target: toolbar.canvas
        function onUiChanged() {
            toolbar.mode = toolbar.readMode()
            toolbar.toolInHand = toolbar.readToolInHand()
        }
        // the choice to hide them is kept (Qt-only config key quickSettingsShown)
        function onReadyChanged() {
            if (toolbar.canvas.ready)
                toolbar.quickSettingsOpen = toolbar.canvas.configInt("quickSettingsShown", 1) !== 0
        }
    }
    onQuickSettingsOpenChanged: if (canvas.ready) canvas.setConfigInt("quickSettingsShown", quickSettingsOpen ? 1 : 0)
    readonly property bool quickSettingsShown: quickSettingsOpen && mode !== "" && !(historyShown && historyPanel.open)

    // the toolbar stack is one width: the wider of the tool row and the row below it (the quick settings;
    //  the History panel is the tool row's own width).  The narrower row grows to it, its items kept
    //  centred (extra room on both outer sides), and the width follows the row below with the spatial
    //  spring, so a tool change never jumps.  Compact: the row is fillWidth, joined to its neighbours.
    readonly property real barNaturalWidth: toolsSegment.naturalWidth
        + (historyShown ? Tokens.segmentGap + historySegment.naturalWidth : 0)
    readonly property real stackTargetWidth: Math.max(barNaturalWidth, compact ? fillWidth : 0,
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

    Column {
        id: column
        spacing: Tokens.segmentGap

        Row {
            id: bar
            spacing: Tokens.segmentGap

            ToolbarSegment {
                id: toolsSegment
                extraLeft: toolbar.historyShown ? toolbar.stackExtra / 2 : toolbar.stackExtra / 2
                extraRight: toolbar.historyShown ? 0 : toolbar.stackExtra / 2
                // joined to History; compact, to the page toolbars either side
                joinLeft: toolbar.compact
                joinRight: true
                joinBottom: toolbar.quickSettingsShown || (toolbar.historyShown && historyPanel.open)

                Repeater {
                    model: toolbar.tools
                    BarButton {
                        required property var modelData
                        visible: toolbar.shownActions.includes(modelData.action)
                        icon: modelData.icon
                        selected: toolAction.checked
                        tooltip: toolAction.tooltip
                        shortcut: toolAction.shortcut
                        onClicked: toolbar.pickTool(modelData)
                        CoreAction { id: toolAction; canvas: toolbar.canvas; name: modelData.action }
                    }
                }
                // the collapsed tools: "… ^", or the tool in hand when it is one of them (selected)
                BarButton {
                    id: overflowButton
                    visible: toolbar.collapsedTools.length > 0
                    icon: toolbar.collapsedToolInHand ? toolbar.collapsedToolInHand.icon : "more_horiz"
                    trailingIcon: overflowMenu.visible ? "expand_more" : "expand_less"
                    selected: toolbar.collapsedToolInHand !== null
                    tooltip: qsTr("More tools")
                    onClicked: {
                        if (overflowMenu.visible)
                            overflowMenu.close()
                        else
                            overflowMenu.openBelow(toolbar.compact ? toolsSegment : overflowButton,
                                false, toolbar.compact ? Tokens.toolbarMenuGap : Tokens.menuOffset)
                    }
                }
            }

            ToolbarSegment {
                id: historySegment
                visible: toolbar.historyShown
                extraRight: toolbar.stackExtra / 2
                joinLeft: true
                joinBottom: toolbar.quickSettingsShown || historyPanel.open

                // a tap is one undo or redo; a drag or a long press opens the History panel for the rest
                //  of the press, a right press opens it on Select recent (ugui's History button)
                HistoryButton {
                    id: undoButton
                    panel: historyPanel
                    icon: "ic_menu_undo"
                    tooltip: undoAction.tooltip
                    shortcut: undoAction.shortcut
                    enabled: undoAction.enabled
                    onClicked: undoAction.trigger()
                }
                HistoryButton {
                    panel: historyPanel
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
            compact: toolbar.compact
            // compact: it keeps what fits under the tool row, the rest goes into its options menu
            availableWidth: toolbar.compact && toolbar.fillWidth > 0 ? toolbar.fillWidth : Number.POSITIVE_INFINITY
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

    // the collapsed tools, in the bar's order, the one in hand selected; picking the one in hand again opens or
    //  closes its quick settings, as on the bar
    MenuPopup {
        id: overflowMenu
        canvas: toolbar.canvas
        groups: [toolbar.collapsedTools.map(tool => ({
            action: tool.action,
            icon: tool.icon,
            checked: tool.action === toolbar.toolInHand,
            onTriggered: () => toolbar.pickTool(tool)
        }))]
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
    //  On a phone it points at the navigation bar's Undo, above it (RichTooltip flips in the bottom half).
    property bool covered: false          // the library is over the editor (Main.qml)
    property bool historyTipUsed: false   // shown this session (ugui: historyTipShown)
    // the History panel a phone's navigation bar opens (Main.qml); its opening takes the tip down too
    property HistoryPanel externalHistoryPanel: null
    Connections {
        target: toolbar.externalHistoryPanel
        function onOpenChanged() { if (toolbar.externalHistoryPanel.open) historyTip.shown = false }
    }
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
        anchorItem: toolbar.compact && toolbar.compactUndoAnchor ? toolbar.compactUndoAnchor : undoButton
        // the row's Help popup opens over the same place; the library covers the button, but not the overlay
        //  the tip is in
        suppressed: quickSettings.helpOpen || toolbar.covered
        // under the quick settings when they show, so the tip never covers them (not on a phone: Undo is at the bottom)
        anchorExtraHeight: toolbar.quickSettingsShown && toolbar.historyShown ? quickSettings.height + Tokens.segmentGap : 0
        placementKey: [toolbar.x, toolbar.y, toolbar.stackWidth, toolbar.parent ? toolbar.parent.width : 0,
            toolbar.compact]
        subhead: toolbar.canvas.translate("History")
        text: toolbar.canvas.translate("Tap to undo. Press and hold, then drag sideways to move "
            + "through history, or up and down to switch between Undo / Redo and Select recent.")
        onDismissed: shown = false
    }
}

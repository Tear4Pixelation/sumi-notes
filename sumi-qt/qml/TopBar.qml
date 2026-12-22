import QtQuick
import Sumi

// The top app bar of the editor, the ugui top tab bar's place (docs/agent/top-tab-bar.md, mode 2): home,
//  the open documents as joined tabs sharing the width equally (capped, floored, eliding), View and the
//  overflow menu at the right.  The bar shows the window's surface, so it and
//  the floating toolbars below sit on one plane.
Rectangle {
    id: bar

    required property SumiCanvas canvas
    signal homeClicked()
    // a right click or long press on Home: ugui's title button opened Recent Documents so
    signal homeMenuRequested(Item button)
    // a tab was clicked: the editor shows again if the home screen was up
    signal tabClicked()
    // the home screen shows: home is the selected button and no tab is active
    property bool homeSelected: false
    // a tab dragged off the bar (scene positions): the canvas splits or the pane shows it (SplitPanes.qml)
    signal tabDragMoved(int index, point scenePos)
    signal tabDropped(int index, point scenePos)
    // the active tab asked for its menu (tapped again, or right click): Main.qml opens it under the chip
    signal tabMenuRequested(int index, Item chip)
    // a tab being dragged along the bar (reordering), not off it: the canvas' drop preview goes
    signal tabDragInBar()
    signal viewClicked(Item button)
    signal overflowClicked(Item button)
    property alias viewButton: viewButton
    property alias overflowButton: overflowButton
    property bool viewMenuOpen: false
    property bool overflowMenuOpen: false

    // reordering: the tab dragged along the bar and the slot it would land in (-1: none).  Dragged off the
    //  bar, a tab is the split drop's instead (SplitPanes.qml), as in the ugui bar (RowDrag over the bar)
    property int dragIndex: -1
    property int dragTarget: -1
    property real dragShift: 0
    function dragTab(index, chip, scenePos) {
        const local = bar.mapFromItem(null, scenePos.x, scenePos.y)
        if (local.y < 0 || local.y > bar.height) {
            // off the bar: the split drop; the chip goes back to its place
            if (dragIndex >= 0)
                endReorder()
            bar.tabDragMoved(index, scenePos)
            return
        }
        bar.tabDragInBar()
        dragIndex = index
        const slot = strip.tabWidth + Tokens.tabSpacing
        const natural = index * slot
        // the chip follows the pointer, kept inside the row of tabs
        dragShift = Math.max(-natural, Math.min((strip.count - 1) * slot - natural, scenePos.x - chip.pressScenePos.x))
        dragTarget = Math.max(0, Math.min(strip.count - 1, Math.round((natural + dragShift) / slot)))
    }
    function endReorder() {
        dragIndex = -1
        dragTarget = -1
        dragShift = 0
    }
    function dropTab(index, scenePos) {
        const local = bar.mapFromItem(null, scenePos.x, scenePos.y)
        const inBar = local.y >= 0 && local.y <= bar.height
        const target = dragTarget
        endReorder()
        if (inBar) {
            if (target >= 0 && target !== index)
                bar.canvas.moveTab(index, target)
        } else {
            bar.tabDropped(index, scenePos)
        }
    }

    // the window's safe area (Main.qml): the bar's surface reaches under the status bar and its controls sit
    //  below it, and clear of a notch or the iPadOS window controls at the sides; all 0 on desktop
    property real insetTop: 0
    property real insetLeft: 0
    property real insetRight: 0
    implicitHeight: Tokens.topBarHeight + insetTop
    // the window's surface shows through: the canvas color, or the frame's while the sidebar is pinned
    color: Tokens.topBarContainer

    // takes presses between the controls, so none reaches the canvas
    MouseArea { anchors.fill: parent }

    IconButton {
        id: home
        contentColor: selected ? Tokens.textOnCurrent : Tokens.leadingIconOnTopBar
        anchors.left: parent.left
        anchors.leftMargin: Tokens.topBarPaddingH + bar.insetLeft
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: bar.insetTop / 2
        icon: "ic_menu_home"
        // ugui's title button, which opens the library
        tooltip: bar.canvas.translate("Documents")
        selected: bar.homeSelected
        onClicked: bar.homeClicked()
        hasSecondary: true
        onSecondaryClicked: bar.homeMenuRequested(home)
    }

    Item {
        id: strip
        anchors.left: home.right
        anchors.leftMargin: Tokens.topBarSpacing
        // on the home screen View is hidden, and the strip takes its place rather than leaving a gap
        anchors.right: viewButton.visible ? viewButton.left : overflowButton.left
        anchors.rightMargin: Tokens.topBarSpacing
        anchors.top: parent.top
        anchors.topMargin: bar.insetTop
        anchors.bottom: parent.bottom
        clip: true
        // the top tab bar setting, on by default; library only, the documents are reached through the
        //  sidebar's Tabs view instead (the bar stays: it holds home, View and the overflow menu)
        visible: bar.canvas.editorTabBar

        readonly property int count: bar.canvas.tabs.length
        // equal shares of the strip, like the ugui bar's fitTabs()
        readonly property real fairShare: count === 0 ? 0 : (width - (count - 1) * Tokens.tabSpacing) / count
        readonly property real cappedWidth: Math.max(Tokens.tabMinWidth, Math.min(Tokens.tabMaxWidth, fairShare))
        // the rest of the strip after the last tab is an empty tab surface joined to it (user: a last tab
        //  ending short of the row's end looked unfinished)
        readonly property real fillerRoom: width - (count === 0 ? 0
            : count * cappedWidth + (count - 1) * Tokens.tabSpacing + Tokens.tabSpacing)
        readonly property bool hasFiller: fillerRoom >= Tokens.tabFillerMinWidth
        // too little left for the filler: the tabs take that sliver too, past their cap, so the row still
        //  ends at the View button (user: three tabs left a gap)
        readonly property real tabWidth: count === 0 ? 0 : hasFiller ? cappedWidth : Math.max(Tokens.tabMinWidth, fairShare)
        readonly property real fillerWidth: fillerRoom

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: Tokens.tabSpacing
            Repeater {
                model: bar.canvas.tabs
                TabChip {
                    id: chip
                    required property string modelData
                    required property int index
                    width: strip.tabWidth
                    title: modelData
                    active: !bar.homeSelected && index === bar.canvas.activeTab
                    joinLeft: index > 0
                    joinRight: index < strip.count - 1 || strip.hasFiller
                    dragged: bar.dragIndex === index
                    shiftAnimated: bar.dragIndex >= 0
                    // the dragged tab follows the pointer; the ones it passes make room, a slot aside
                    shift: dragged ? bar.dragShift
                        : bar.dragIndex < 0 ? 0
                        : bar.dragIndex < index && index <= bar.dragTarget ? -(strip.tabWidth + Tokens.tabSpacing)
                        : bar.dragTarget <= index && index < bar.dragIndex ? strip.tabWidth + Tokens.tabSpacing : 0
                    onClicked: {
                        // the active tab tapped again opens its menu (ugui's onTab); from the home screen
                        //  it only goes back to the editor
                        const wasActive = active
                        bar.tabClicked()
                        if (index !== bar.canvas.activeTab)
                            bar.canvas.switchToTab(index)
                        else if (wasActive)
                            bar.tabMenuRequested(index, chip)
                    }
                    onMenuRequested: if (active) bar.tabMenuRequested(index, chip)
                    onCloseClicked: bar.canvas.closeTab(index)
                    onDragMoved: scenePos => bar.dragTab(index, chip, scenePos)
                    onDragReleased: scenePos => bar.dropTab(index, scenePos)
                }
            }

            Rectangle {
                visible: strip.hasFiller
                width: Math.max(0, strip.fillerWidth)
                height: Tokens.tabHeight
                readonly property real leftRadius: strip.count > 0 ? Tokens.innerCorner : Tokens.tabCorner
                topLeftRadius: leftRadius
                bottomLeftRadius: leftRadius
                topRightRadius: Tokens.tabCorner
                bottomRightRadius: Tokens.tabCorner
                color: Tokens.tabContainer
            }
        }
    }

    IconButton {
        id: viewButton
        anchors.right: overflowButton.left
        anchors.rightMargin: Tokens.topBarSpacing
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: bar.insetTop / 2
        icon: "ic_menu_view"
        tooltip: bar.canvas.translate("View")
        // the view menu is the editor's
        visible: !bar.homeSelected
        highlighted: bar.viewMenuOpen
        onPressed: bar.viewClicked(viewButton)
    }

    IconButton {
        id: overflowButton
        anchors.right: parent.right
        anchors.rightMargin: Tokens.topBarPaddingH + bar.insetRight
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: bar.insetTop / 2
        icon: "ic_menu_overflow"
        tooltip: bar.canvas.title("actionOverflow_Menu")
        highlighted: bar.overflowMenuOpen
        onPressed: bar.overflowClicked(overflowButton)
    }
}

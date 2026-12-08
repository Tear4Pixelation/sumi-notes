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
    // a tab was clicked: the editor shows again if the home screen was up
    signal tabClicked()
    // the home screen shows: home is the selected button and no tab is active
    property bool homeSelected: false
    // a tab dragged off the bar (scene positions): the canvas splits or the pane shows it (SplitPanes.qml)
    signal tabDragMoved(int index, point scenePos)
    signal tabDropped(int index, point scenePos)
    signal viewClicked(Item button)
    signal overflowClicked(Item button)
    property alias viewButton: viewButton
    property alias overflowButton: overflowButton
    property bool viewMenuOpen: false
    property bool overflowMenuOpen: false

    implicitHeight: Tokens.topBarHeight
    // the window's surface shows through: the canvas color, or the frame's while the sidebar is pinned
    color: "transparent"

    // takes presses between the controls, so none reaches the canvas
    MouseArea { anchors.fill: parent }

    IconButton {
        id: home
        anchors.left: parent.left
        anchors.leftMargin: Tokens.topBarPaddingH
        anchors.verticalCenter: parent.verticalCenter
        icon: "ic_menu_home"
        selected: bar.homeSelected
        onClicked: bar.homeClicked()
    }

    Item {
        id: strip
        anchors.left: home.right
        anchors.leftMargin: Tokens.topBarSpacing
        // on the home screen View is hidden, and the strip takes its place rather than leaving a gap
        anchors.right: viewButton.visible ? viewButton.left : overflowButton.left
        anchors.rightMargin: Tokens.topBarSpacing
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        clip: true
        // the top tab bar setting, on by default; off, the documents are reached some other way (the
        //  ugui app: the sidebar's Tabs view, not in the Qt UI yet)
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
                    required property string modelData
                    required property int index
                    width: strip.tabWidth
                    title: modelData
                    active: !bar.homeSelected && index === bar.canvas.activeTab
                    joinLeft: index > 0
                    joinRight: index < strip.count - 1 || strip.hasFiller
                    onClicked: {
                        bar.tabClicked()
                        if (index !== bar.canvas.activeTab)
                            bar.canvas.switchToTab(index)
                    }
                    onCloseClicked: bar.canvas.closeTab(index)
                    onDragMoved: scenePos => bar.tabDragMoved(index, scenePos)
                    onDragReleased: scenePos => bar.tabDropped(index, scenePos)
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
        icon: "ic_menu_view"
        // the view menu is the editor's
        visible: !bar.homeSelected
        highlighted: bar.viewMenuOpen
        onPressed: bar.viewClicked(viewButton)
    }

    IconButton {
        id: overflowButton
        anchors.right: parent.right
        anchors.rightMargin: Tokens.topBarPaddingH
        anchors.verticalCenter: parent.verticalCenter
        icon: "ic_menu_overflow"
        highlighted: bar.overflowMenuOpen
        onPressed: bar.overflowClicked(overflowButton)
    }
}

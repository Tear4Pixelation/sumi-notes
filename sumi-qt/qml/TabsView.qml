import QtQuick
import Sumi

// The sidebar's Tabs view (ugui sidebartabs.cpp, docs/agent/editor-tabs.md): the open documents as rows.  A row
//  switches to its tab, its x closes it, and dragging a row up or down reorders the tabs (a bar shows where
//  it lands; the order is saved as openTabs).  The current tab is the selected row.
Item {
    id: view

    required property SumiCanvas canvas
    // a row switched the tab: a floating sidebar gets out of the way
    signal navigated()

    // the row being dragged and the row it would take the place of (-1: none)
    property int dragSource: -1
    property int dragTarget: -1
    readonly property real rowStep: Tokens.rowHeight + Tokens.rowGap

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: view.canvas.tabs
        interactive: view.dragSource < 0

        delegate: Item {
            id: slot
            required property string modelData
            required property int index
            width: ListView.view.width
            height: view.rowStep
            // the dragged row is drawn over its neighbours
            z: drag.active ? 2 : 0

            SidebarRow {
                id: row
                width: slot.width
                label: slot.modelData
                icon: "ic_menu_document"
                selected: slot.index === view.canvas.activeTab
                opacity: drag.active ? Tokens.pageDragGhostOpacity : 1
                extras: [{ icon: "ic_menu_cancel", shown: true, onClicked: () => view.canvas.closeTab(slot.index) }]
                onClicked: {
                    if (slot.index !== view.canvas.activeTab)
                        view.canvas.switchToTab(slot.index)
                    view.navigated()
                }

                // y only; a drag steals the press from the row's own mouse area, so it is no click
                DragHandler {
                    id: drag
                    xAxis.enabled: false
                    yAxis.minimum: -slot.y
                    yAxis.maximum: list.contentHeight - slot.y - row.height
                    onActiveChanged: {
                        if (active) {
                            view.dragSource = slot.index
                            view.dragTarget = slot.index
                        } else {
                            const source = view.dragSource
                            const target = view.dragTarget
                            view.dragSource = -1
                            view.dragTarget = -1
                            row.y = 0
                            if (source >= 0 && target >= 0 && target !== source)
                                view.canvas.moveTab(source, target)
                        }
                    }
                }
                onYChanged: {
                    if (drag.active)
                        view.dragTarget = Math.max(0, Math.min(view.canvas.tabs.length - 1,
                            Math.round((slot.y + y) / view.rowStep)))
                }
            }
        }

        // where the dragged row would land: a bar on the edge of the row it takes the place of, on the side
        //  it comes from
        Rectangle {
            parent: list.contentItem
            z: 3
            visible: view.dragSource >= 0 && view.dragTarget !== view.dragSource
            x: Tokens.rowPaddingH
            width: list.width - 2 * Tokens.rowPaddingH
            height: Tokens.pageDropBarWidth
            radius: height / 2
            color: Tokens.pageDropBar
            y: (view.dragTarget + (view.dragTarget > view.dragSource ? 1 : 0)) * view.rowStep - height / 2
        }
    }

    Text {
        visible: list.count === 0
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Tokens.sectionHeaderPaddingStart
        wrapMode: Text.Wrap
        text: qsTr("No open documents. + opens the library.")
        color: Tokens.rowSubtle
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.bodyMediumSize
    }
}

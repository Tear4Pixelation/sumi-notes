import QtQuick
import Sumi

// The canvas's panes (docs/agent/qt-spike.md "Split view"): one SumiPane per core ScribbleArea.  Unsplit,
//  pane 0 fills the canvas.  Split (the core's actionSplitView / actionSplitH12..V21, or a tab dropped on the
//  canvas), the two halves are connected surfaces: the window's frame shows in the gap between them, the
//  corners facing it are rounded, and a drag handle in the gap moves the divider.  The active half - the
//  one the toolbar, the menus and the tabs act on - carries a ring and its name chip in the current
//  container colour; a press anywhere in the other half makes that one active (the core does it).
//  Lay it over the SumiCanvas, the same size: the canvas draws every pane in the place its item is.
Item {
    id: panes

    required property SumiCanvas canvas
    // the canvas pane's own corners (rounded while the sidebar is pinned); the split's outer corners follow
    property real outerCorner: 0
    // a floating control drawn over the panes (the navigation bar), in the panes' coordinates; a name chip
    //  that would sit under it moves up above it
    property rect avoidRect: Qt.rect(0, 0, 0, 0)
    // the fresh second pane's "Open Document": the host shows the library, which opens into the active pane
    signal openDocumentRequested()

    // 1 pane 1 below, 2 above, 3 right, 4 left (the core's SPLIT_H12, H21, V12, V21)
    readonly property int layout: canvas.ready ? canvas.splitLayout : 0
    readonly property bool split: layout > 0
    readonly property bool stacked: layout === 1 || layout === 2
    readonly property bool secondLeads: layout === 2 || layout === 4  // pane 1 at the top or left
    // the leading (top or left) pane's share; a new split starts at half, as ugui's does
    property real fraction: 0.5
    onSplitChanged: if (split) fraction = 0.5

    readonly property real extent: stacked ? height : width
    readonly property real usable: Math.max(0, extent - Tokens.splitGap)
    readonly property real leadingSize: {
        if (!split)
            return extent
        const least = Math.min(Tokens.splitMinPaneSize, usable / 2)
        return Math.round(Math.max(least, Math.min(usable - least, usable * fraction)))
    }
    readonly property real trailingStart: leadingSize + Tokens.splitGap

    function paneRect(pane) {
        if (!split)
            return Qt.rect(0, 0, width, height)
        const leads = (pane === 1) === secondLeads
        if (stacked)
            return leads ? Qt.rect(0, 0, width, leadingSize) : Qt.rect(0, trailingStart, width, height - trailingStart)
        return leads ? Qt.rect(0, 0, leadingSize, height) : Qt.rect(trailingStart, 0, width - trailingStart, height)
    }
    function paneItem(pane) { return pane === 1 ? secondPane : firstPane }
    // which corners of a pane face the divider: [topLeft, topRight, bottomRight, bottomLeft]
    function facingCorners(pane) {
        if (!split)
            return [false, false, false, false]
        const leads = (pane === 1) === secondLeads
        if (stacked)
            return leads ? [false, false, true, true] : [true, true, false, false]
        return leads ? [false, true, true, false] : [true, false, false, true]
    }
    function cornerRadius(pane, index) {
        return facingCorners(pane)[index] ? Tokens.splitInnerCorner : outerCorner
    }
    function paneTitle(pane) {
        const tab = canvas.paneTabs[pane]
        return tab >= 0 && tab < canvas.tabs.length ? canvas.tabs[tab] : qsTr("Untitled")
    }

    // --- the panes themselves: the core draws each into its item's place and takes its input
    SumiPane {
        id: firstPane
        canvas: panes.canvas
        pane: 0
        readonly property rect place: panes.paneRect(0)
        x: place.x; y: place.y; width: place.width; height: place.height
    }
    SumiPane {
        id: secondPane
        canvas: panes.canvas
        pane: 1
        visible: panes.split
        readonly property rect place: panes.paneRect(1)
        x: place.x; y: place.y; width: place.width; height: place.height
    }

    // --- each pane's scroller, over its place
    Repeater {
        model: 2
        ScrollerOverlay {
            required property int index
            readonly property rect place: panes.paneRect(index)
            paneShown: index === 0 || panes.split
            pane: panes.paneItem(index)
            canvas: panes.canvas
            x: place.x; y: place.y; width: place.width; height: place.height
        }
    }

    // --- the divider: the window's frame in the gap, the facing corners rounded back to it, the handle
    Rectangle {
        id: gap
        visible: panes.split
        color: Tokens.splitDivider
        x: panes.stacked ? 0 : panes.leadingSize
        y: panes.stacked ? panes.leadingSize : 0
        width: panes.stacked ? panes.width : Tokens.splitGap
        height: panes.stacked ? Tokens.splitGap : panes.height
    }
    Repeater {
        model: 2
        PaneCorners {
            required property int index
            readonly property var facing: panes.facingCorners(index)
            readonly property rect place: panes.paneRect(index)
            visible: panes.split
            x: place.x; y: place.y; width: place.width; height: place.height
            radius: Tokens.splitInnerCorner
            color: Tokens.splitDivider
            topLeft: facing[0]; topRight: facing[1]; bottomRight: facing[2]; bottomLeft: facing[3]
        }
    }

    // "Fit" over the pane being zoomed (the active one: every zoom gesture makes its pane active first)
    FitHint {
        canvas: panes.canvas
        readonly property rect place: panes.paneRect(panes.split && panes.canvas.activePane === 1 ? 1 : 0)
        x: Math.round(place.x + (place.width - width) / 2)
        y: Math.round(place.y + (place.height - height) / 2)
    }

    // the second pane, fresh: what should it show (ugui's split placeholder)
    Rectangle {
        id: placeholder
        visible: panes.split && panes.canvas.splitPlaceholder
        readonly property rect place: panes.paneRect(1)
        x: place.x; y: place.y; width: place.width; height: place.height
        color: Tokens.splitPlaceholder
        topLeftRadius: panes.cornerRadius(1, 0)
        topRightRadius: panes.cornerRadius(1, 1)
        bottomRightRadius: panes.cornerRadius(1, 2)
        bottomLeftRadius: panes.cornerRadius(1, 3)
        // takes the presses, so none draws in the pane behind
        MouseArea { anchors.fill: parent }

        Column {
            anchors.centerIn: parent
            spacing: Tokens.segmentGap
            Repeater {
                model: [
                    { text: qsTr("Open Document…"), icon: "ic_menu_folder", open: true },
                    { text: qsTr("This Document"), icon: "ic_menu_document", open: false }
                ]
                Item {
                    id: choice
                    required property var modelData
                    required property int index
                    width: Math.max(choiceRow.implicitWidth + 2 * Tokens.menuItemPaddingH, Tokens.dropdownMinWidth)
                    height: Tokens.toolbarHeight
                    // connected surfaces: full outer corners, inner corners where they meet
                    readonly property real topCorner: index === 0 ? height / 2 : Tokens.innerCorner
                    readonly property real bottomCorner: index === 1 ? height / 2 : Tokens.innerCorner
                    Rectangle {
                        anchors.fill: parent
                        color: Tokens.toolbarContainer
                        topLeftRadius: choice.topCorner; topRightRadius: choice.topCorner
                        bottomLeftRadius: choice.bottomCorner; bottomRightRadius: choice.bottomCorner
                    }
                    Rectangle {
                        anchors.fill: parent
                        color: Tokens.iconOnToolbar
                        opacity: choiceMouse.pressed ? Tokens.pressedStateOpacity : choiceMouse.containsMouse ? Tokens.hoverStateOpacity : 0
                        topLeftRadius: choice.topCorner; topRightRadius: choice.topCorner
                        bottomLeftRadius: choice.bottomCorner; bottomRightRadius: choice.bottomCorner
                    }
                    Row {
                        id: choiceRow
                        anchors.centerIn: parent
                        spacing: Tokens.menuIconLabelGap
                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: choice.modelData.icon
                            color: Tokens.iconOnToolbar
                            size: Tokens.menuIconSize
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: choice.modelData.text
                            color: Tokens.iconOnToolbar
                            font.family: Tokens.fontFamily
                            font.pixelSize: Tokens.labelLargeSize
                            font.weight: Tokens.labelLargeWeight
                        }
                    }
                    MouseArea {
                        id: choiceMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            panes.canvas.dismissSplitPlaceholder()
                            if (choice.modelData.open)
                                panes.openDocumentRequested()
                        }
                    }
                }
            }
        }
    }

    // the active half: a ring inside its edge, in the colour of where you are
    Rectangle {
        id: activeMarker
        visible: panes.split
        readonly property int pane: panes.canvas.activePane
        readonly property rect place: panes.paneRect(pane)
        x: place.x; y: place.y; width: place.width; height: place.height
        color: "transparent"
        border.width: Tokens.splitMarkerWidth
        border.color: Tokens.splitActiveMarker
        topLeftRadius: panes.cornerRadius(pane, 0)
        topRightRadius: panes.cornerRadius(pane, 1)
        bottomRightRadius: panes.cornerRadius(pane, 2)
        bottomLeftRadius: panes.cornerRadius(pane, 3)
    }

    // each half's name, bottom left, with its close button; the active one in the current container
    Repeater {
        model: panes.split ? 2 : 0
        Item {
            id: chip
            required property int index
            readonly property bool active: panes.canvas.activePane === index
            readonly property rect place: panes.paneRect(index)
            readonly property color contentColor: active ? Tokens.textOnSplitChipActive : Tokens.textOnSplitChip
            x: place.x + Tokens.toolbarMargin
            readonly property real restingY: place.y + place.height - height - Tokens.toolbarMargin
            readonly property bool underAvoid: panes.avoidRect.width > 0
                && x < panes.avoidRect.x + panes.avoidRect.width && x + width > panes.avoidRect.x
                && restingY < panes.avoidRect.y + panes.avoidRect.height && restingY + height > panes.avoidRect.y
            y: underAvoid ? panes.avoidRect.y - height - Tokens.sidebarFloatingGap : restingY
            height: Tokens.splitChipHeight
            width: Math.min(Tokens.splitChipMaxWidth, place.width - 2 * Tokens.toolbarMargin,
                Tokens.splitChipPaddingH + chipLabel.implicitWidth + Tokens.topBarSpacing + Tokens.splitChipCloseSize
                + (Tokens.splitChipHeight - Tokens.splitChipCloseSize) / 2)

            Rectangle {
                anchors.fill: parent
                radius: height / 2
                color: chip.active ? Tokens.splitChipActive : Tokens.splitChip
                Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
            }
            Rectangle {
                anchors.fill: parent
                radius: height / 2
                color: chip.contentColor
                opacity: chipMouse.pressed ? Tokens.pressedStateOpacity : chipMouse.containsMouse ? Tokens.hoverStateOpacity : 0
            }
            MouseArea {
                id: chipMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: panes.canvas.activatePane(chip.index)
            }
            Text {
                id: chipLabel
                anchors.left: parent.left
                anchors.leftMargin: Tokens.splitChipPaddingH
                anchors.right: chipClose.left
                anchors.rightMargin: Tokens.topBarSpacing
                anchors.verticalCenter: parent.verticalCenter
                text: panes.paneTitle(chip.index)
                elide: Text.ElideRight
                color: chip.contentColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
            Item {
                id: chipClose
                width: Tokens.splitChipCloseSize
                height: Tokens.splitChipCloseSize
                anchors.right: parent.right
                anchors.rightMargin: (Tokens.splitChipHeight - Tokens.splitChipCloseSize) / 2
                anchors.verticalCenter: parent.verticalCenter
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: chip.contentColor
                    opacity: closeMouse.pressed ? Tokens.pressedStateOpacity : closeMouse.containsMouse ? Tokens.hoverStateOpacity : 0
                }
                Icon {
                    anchors.centerIn: parent
                    name: "ic_menu_cancel"
                    color: chip.contentColor
                    size: Tokens.tabCloseIconSize
                }
                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: panes.canvas.closePane(chip.index)
                }
            }
        }
    }

    // the drag handle, centred in the gap; its band reaches into both panes so it is easy to take
    MouseArea {
        id: divider
        visible: panes.split
        readonly property real band: Tokens.splitDividerHitSize
        x: panes.stacked ? 0 : panes.leadingSize + Tokens.splitGap / 2 - band / 2
        y: panes.stacked ? panes.leadingSize + Tokens.splitGap / 2 - band / 2 : 0
        width: panes.stacked ? panes.width : band
        height: panes.stacked ? band : panes.height
        hoverEnabled: true
        preventStealing: true
        cursorShape: panes.stacked ? Qt.SplitVCursor : Qt.SplitHCursor
        onPositionChanged: mouse => {
            if (!pressed || panes.usable <= 0)
                return
            const point = mapToItem(panes, mouse.x, mouse.y)
            const along = (panes.stacked ? point.y : point.x) - Tokens.splitGap / 2
            panes.fraction = Math.max(0, Math.min(1, along / panes.usable))
        }

        Rectangle {
            anchors.centerIn: parent
            readonly property real thickness: divider.pressed ? Tokens.splitHandleThicknessPressed : Tokens.splitHandleThickness
            width: panes.stacked ? Tokens.splitHandleLength : thickness
            height: panes.stacked ? thickness : Tokens.splitHandleLength
            radius: thickness / 2
            color: divider.pressed ? Tokens.splitHandlePressed : Tokens.splitHandle
            Behavior on width { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
            Behavior on height { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
        }
    }

    // --- a tab dragged off the top bar onto the canvas (ugui: ScribbleApp::previewTabDrop/dropTabOnCanvas):
    //  split, it replaces what the pane under the pointer shows; unsplit, the second pane opens on the
    //  pane's nearest edge.  Positions are the scene's.
    Rectangle {
        id: dropPreview
        visible: false
        color: Tokens.splitDropPreview
        opacity: Tokens.splitDropPreviewOpacity
        radius: Tokens.splitInnerCorner
    }

    function paneAtScene(scenePos) {
        for (const pane of (split ? [0, 1] : [0])) {
            const item = paneItem(pane)
            const local = item.mapFromItem(null, scenePos.x, scenePos.y)
            if (item.contains(local))
                return pane
        }
        return -1
    }
    // where the drop would go: {pane, edge, rect (in this item)} or null
    function dropTarget(scenePos) {
        const pane = paneAtScene(scenePos)
        if (pane < 0)
            return null
        const place = paneRect(pane)
        if (split)
            return { pane: pane, edge: -1, rect: place }
        const item = paneItem(pane)
        const local = item.mapFromItem(null, scenePos.x, scenePos.y)
        const edge = canvas.tabDropEdge(item.width, item.height, local.x, local.y)
        const half = Math.max(0, (edge < 2 ? place.width : place.height) - Tokens.splitGap) / 2
        const rect = edge === 0 ? Qt.rect(place.x, place.y, half, place.height)
            : edge === 1 ? Qt.rect(place.x + place.width - half, place.y, half, place.height)
            : edge === 2 ? Qt.rect(place.x, place.y, place.width, half)
            : Qt.rect(place.x, place.y + place.height - half, place.width, half)
        return { pane: pane, edge: edge, rect: rect }
    }
    function previewTabDrop(scenePos) {
        const target = dropTarget(scenePos)
        dropPreview.visible = target !== null
        if (target) {
            dropPreview.x = target.rect.x
            dropPreview.y = target.rect.y
            dropPreview.width = target.rect.width
            dropPreview.height = target.rect.height
        }
    }
    function dropTab(tabIndex, scenePos) {
        const target = dropTarget(scenePos)
        dropPreview.visible = false
        if (target)
            canvas.dropTab(tabIndex, target.pane, target.edge)
    }
    function cancelTabDrop() { dropPreview.visible = false }
}

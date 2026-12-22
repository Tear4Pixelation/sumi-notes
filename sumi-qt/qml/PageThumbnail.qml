import QtQuick
import QtQuick.Effects
import QtQuick.Window
import Sumi

// One cell of the Pages view's grid (PagesView): the page fitted into a 1:√2 frame, bottom aligned as the
//  ugui cells and page cards are, its number under it.  The page you are on has its cell in currentContainer
//  (the sidebar's "where you are"); in select mode a check badge on each page and a ring on the selected ones.
//  Until its thumbnail is drawn a page shows its paper colour in its own shape (document data, not a token).
// Tap: go to the page, or toggle it in select mode.  A drag that starts sideways picks it up (vertical
//  drags scroll the grid: the ugui rule).  Right click or long press: the page's menu (not in select mode).
Item {
    id: cell

    required property int index
    required property PagesView view
    readonly property var page: view.canvas.pages[index] || ({ uid: 0, revision: 0, aspect: Tokens.pageFrameAspect, paper: "white" })
    readonly property bool current: index === view.canvas.currentPage - 1
    readonly property bool selectMode: view.controller.active
    readonly property bool checked: selectMode && view.controller.isSelected(page.uid)
    // "before" / "after": the dragged pages land on this edge
    readonly property string dropEdge: view.dropAllowed && view.dropTarget === index ? (view.dropFront ? "before" : "after") : ""
    readonly property bool beingDragged: view.dragging && view.dragCarried.indexOf(index) >= 0

    // PagesView hands out thumbnails one per event loop turn, visible cells first (lazy, like the ugui timer)
    property bool thumbWanted: false
    readonly property int thumbWidthPx: Math.round(pageFace.width * Screen.devicePixelRatio)
    readonly property string thumbnailUrl: thumbWanted && page.uid > 0 && thumbWidthPx > 0
        ? "image://page/" + page.uid + "?" + page.revision : ""
    Component.onCompleted: view.requestThumbnail(cell)
    Component.onDestruction: view.forgetThumbnail(cell)

    width: view.cellWidth
    height: view.cellHeight

    Rectangle {
        anchors.fill: parent
        radius: Tokens.pageCellCorner
        color: cell.current ? Tokens.pageCellCurrent : "transparent"
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
    }
    // state layer
    Rectangle {
        anchors.fill: parent
        radius: Tokens.pageCellCorner
        color: cell.current ? Tokens.textOnPageCellCurrent : Tokens.pageCellHover
        opacity: mouse.pressed && !cell.view.dragging ? Tokens.pressedStateOpacity : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
    }

    Item {
        id: frame
        x: Tokens.pageCellPadding
        y: Tokens.pageCellPadding
        width: parent.width - 2 * Tokens.pageCellPadding
        height: width * Tokens.pageFrameAspect
        opacity: cell.beingDragged ? Tokens.disabledContentOpacity : 1

        // the page at its proportions, fitted and bottom aligned
        Item {
            id: pageFace
            readonly property bool tall: cell.page.aspect >= Tokens.pageFrameAspect
            width: tall ? frame.height / cell.page.aspect : frame.width
            height: tall ? frame.height : frame.width * cell.page.aspect
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom

            Rectangle {
                id: placeholder
                anchors.fill: parent
                radius: Tokens.pageThumbCorner
                color: cell.page.paper
            }
            Image {
                id: thumbnail
                anchors.fill: parent
                visible: status === Image.Ready
                asynchronous: false   // the core is single threaded: the provider draws on the GUI thread
                cache: false          // PageProvider keeps its own, by uid and revision
                sourceSize.width: cell.thumbWidthPx
                source: cell.thumbnailUrl
                layer.enabled: true
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: thumbnailMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }
            }
            Item {
                id: thumbnailMask
                anchors.fill: parent
                layer.enabled: true
                visible: false
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.pageThumbCorner
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: Tokens.pageThumbCorner
                color: "transparent"
                border.width: 1
                border.color: Tokens.pageOutline
            }
            // selected: a ring just outside the page
            Rectangle {
                visible: cell.checked
                anchors.fill: parent
                anchors.margins: -Tokens.pageRingWidth
                radius: Tokens.pageThumbCorner + Tokens.pageRingWidth
                color: "transparent"
                border.width: Tokens.pageRingWidth
                border.color: Tokens.pageSelectedRing
            }
            // select mode: every page shows it can be picked
            Rectangle {
                visible: cell.selectMode
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: Tokens.pageBadgeInset
                width: Tokens.pageBadgeSize
                height: width
                radius: width / 2
                color: cell.checked ? Tokens.pageBadgeChecked : Tokens.pageBadgeUnchecked
                border.width: cell.checked ? 0 : Tokens.pageBadgeBorder
                border.color: Tokens.pageBadgeOutline
                Icon {
                    visible: cell.checked
                    anchors.centerIn: parent
                    name: "ic_menu_accept"
                    size: Tokens.pageBadgeIconSize
                    color: Tokens.iconOnPageBadge
                }
            }
        }
    }

    Text {
        anchors.top: frame.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: Tokens.pageNumberHeight
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: cell.index + 1
        color: cell.current ? Tokens.textOnPageCellCurrent : Tokens.pageNumber
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.labelMediumSize
        font.weight: Tokens.labelLargeWeight
    }

    // where the dragged pages will land: the trailing edge, or page 1's leading edge for the front
    Rectangle {
        visible: cell.dropEdge !== ""
        x: cell.dropEdge === "before" ? (Tokens.pageCellPadding - Tokens.pageDropBarWidth) / 2
            : cell.width - (Tokens.pageCellPadding + Tokens.pageDropBarWidth) / 2
        y: frame.y
        width: Tokens.pageDropBarWidth
        height: frame.height
        radius: width / 2
        color: Tokens.pageDropBar
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        property point pressPoint
        property bool dragged: false
        onPressed: mouse => {
            pressPoint = Qt.point(mouse.x, mouse.y)
            dragged = false
            preventStealing = false
        }
        onPositionChanged: mouse => {
            if (!pressed || (mouse.buttons & Qt.LeftButton) === 0)
                return
            const viewPoint = mapToItem(cell.view, mouse.x, mouse.y)
            if (dragged) {
                cell.view.dragTo(viewPoint.x, viewPoint.y)
                return
            }
            const dx = mouse.x - pressPoint.x
            const dy = mouse.y - pressPoint.y
            // sideways first picks the page up; a vertical drag is left to the grid, which scrolls
            if (Math.abs(dx) > Qt.styleHints.startDragDistance && Math.abs(dx) > Math.abs(dy)) {
                dragged = true
                preventStealing = true
                cell.view.beginDrag(cell, viewPoint.x, viewPoint.y)
            }
        }
        onReleased: {
            if (dragged)
                cell.view.endDrag()
        }
        onCanceled: {
            if (dragged)
                cell.view.cancelDrag()
            dragged = false
        }
        onClicked: mouse => {
            if (dragged)
                return
            if (mouse.button === Qt.RightButton)
                cell.view.openPageMenu(cell, mouse.x, mouse.y)
            else
                cell.view.pageTapped(cell.index)
        }
        onPressAndHold: mouse => {
            if (!dragged) {
                Haptics.tick("long press")
                cell.view.openPageMenu(cell, mouse.x, mouse.y)
            }
        }
    }
}

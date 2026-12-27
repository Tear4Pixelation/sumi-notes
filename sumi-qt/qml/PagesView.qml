import QtQuick
import Sumi

// The sidebar's Pages view (docs/agent/page-management.md, the ugui Sidebar's "Pages view"): the document's
//  pages as a two-column thumbnail grid (PageThumbnail).  Tap goes to a page; in select mode (PagesController,
//  the bar is PageSelectBar) a tap toggles it.  Dragging a page onto another puts it straight after that one;
//  the leading half of page 1 means before it, the one way to the front.  Right click / long press: Export
//  PDF, Export Notebook, Export PNG, Delete Page for that page.
// The grid follows the current page: centered when the view is shown, followed when the page changes and
//  its cell is not fully visible, but not within pageFollowPauseMs of a user scroll.
// Thumbnails: image://page/ (PageProvider).  A GridView makes only the cells on screen and its cache
//  buffer.  Those get their thumbnail one per frame (requestThumbnail), and not before the view is on screen
//  nor while the canvas is being used: a thumbnail is drawn on the GUI thread and holds everything up.
Item {
    id: pagesView

    required property SumiCanvas canvas
    required property PagesController controller
    // shown in a visible sidebar: the grid is empty otherwise, so a hidden sidebar draws nothing
    property bool active: false
    // a tap went to a page: a floating sidebar gets out of the way
    signal navigated()

    readonly property real cellWidth: Math.floor(grid.width / Tokens.pageGridColumns)
    readonly property real cellHeight: Math.round((cellWidth - 2 * Tokens.pageCellPadding) * Tokens.pageFrameAspect)
        + Tokens.pageCellPadding + Tokens.pageNumberHeight

    function pageTapped(pagenum) {
        if (controller.active) {
            controller.toggle(canvas.pages[pagenum].uid)
            return
        }
        canvas.jumpToPage(pagenum)
        navigated()
    }

    GridView {
        id: grid
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cellWidth: pagesView.cellWidth
        cellHeight: pagesView.cellHeight
        // the page count, not the list: a stroke changes canvas.pages (a revision) but not its length, so the
        //  cells stay and only their thumbnails follow
        model: pagesView.active ? pagesView.canvas.pages.length : 0
        delegate: PageThumbnail { view: pagesView }
        onMovementStarted: pagesView.lastUserScroll = Date.now()
        onMovementEnded: pagesView.lastUserScroll = Date.now()
    }

    // --- thumbnails, one per frame: cells ask as they are made, visible ones first
    property double shownAt: 0
    property var pendingThumbnails: []
    function requestThumbnail(cell) {
        if (canvas.pageThumbnailCached(cell.page.uid, cell.page.revision, cell.thumbWidthPx)) {
            cell.thumbWanted = true
            return
        }
        pendingThumbnails.push(cell)
        thumbnailTimer.start()
    }
    function forgetThumbnail(cell) {
        const at = pendingThumbnails.indexOf(cell)
        if (at >= 0)
            pendingThumbnails.splice(at, 1)
    }
    Timer {
        id: thumbnailTimer
        interval: Tokens.pageThumbnailPaceMs
        repeat: true
        onTriggered: {
            if (Date.now() - pagesView.shownAt < Tokens.pageThumbnailDelayMs || !pagesView.canvas.restingForIdleWork())
                return
            const cell = pagesView.pendingThumbnails.shift()
            if (cell)
                cell.thumbWanted = true
            if (pagesView.pendingThumbnails.length === 0)
                stop()
            else
                restart()   // from now: drawing takes longer than the interval, and an overdue timer fires at once
        }
    }

    // --- following the current page
    property double lastUserScroll: 0
    readonly property int currentIndex: canvas.currentPage - 1
    function cellFullyVisible(index) {
        const top = Math.floor(index / Tokens.pageGridColumns) * cellHeight + grid.originY
        return top >= grid.contentY && top + cellHeight <= grid.contentY + grid.height
    }
    function centerCurrent() {
        if (active && currentIndex >= 0 && currentIndex < grid.count)
            grid.positionViewAtIndex(currentIndex, GridView.Center)
    }
    function followCurrent() {
        if (!active || dragging || currentIndex < 0 || currentIndex >= grid.count || cellFullyVisible(currentIndex))
            return
        if (grid.moving || Date.now() - lastUserScroll < Tokens.pageFollowPauseMs) {
            followRetry.restart()
            return
        }
        centerCurrent()
    }
    onCurrentIndexChanged: followCurrent()
    // shown (opened, the view picked, pinned or unpinned) or another document: centered
    onActiveChanged: {
        if (!active)
            return
        shownAt = Date.now()
        Qt.callLater(centerCurrent)
    }
    readonly property int documentTab: canvas.activeTab
    onDocumentTabChanged: Qt.callLater(centerCurrent)
    Timer {
        id: followRetry
        interval: Tokens.pageFollowPauseMs / 4
        onTriggered: pagesView.followCurrent()
    }

    // --- dragging pages onto another
    property bool dragging: false
    property int dragSource: -1
    property var dragCarried: []      // the pages that move, in document order
    property point dragPoint          // in this item
    property int dropTarget: -1
    property bool dropFront: false
    property bool dropAllowed: false
    // the dragged cell's thumbnail, the same URL and size so the ghost is served from PageProvider's cache
    property url dragThumbUrl: ""
    property int dragThumbPx: 0

    function beginDrag(cell, viewX, viewY) {
        const source = cell.index
        dragSource = source
        dragThumbUrl = cell.thumbnailUrl
        dragThumbPx = cell.thumbWidthPx
        dragCarried = controller.movingPages(source)
        dragging = true
        dragTo(viewX, viewY)
    }
    function dragTo(viewX, viewY) {
        dragPoint = Qt.point(viewX, viewY)
        updateDropTarget()
    }
    function updateDropTarget() {
        const contentPoint = mapToItem(grid.contentItem, dragPoint.x, dragPoint.y)
        const target = grid.indexAt(contentPoint.x, contentPoint.y)
        // the leading half of page 1 is the front
        dropFront = target === 0 && contentPoint.x < cellWidth / 2
        dropTarget = target
        dropAllowed = target >= 0 && controller.dropAllowed(dragSource, target, dropFront)
    }
    function endDrag() {
        if (dragging && dropAllowed)
            controller.drop(dragSource, dropTarget, dropFront)
        cancelDrag()
    }
    function cancelDrag() {
        dragging = false
        dragSource = -1
        dragCarried = []
        dragThumbUrl = ""
        dropTarget = -1
        dropAllowed = false
    }

    // near the grid's top or bottom a drag scrolls it
    readonly property int autoScrollDirection: !dragging ? 0
        : dragPoint.y < Tokens.pageAutoScrollZone ? -1
        : dragPoint.y > height - Tokens.pageAutoScrollZone ? 1 : 0
    Timer {
        interval: Tokens.pageAutoScrollMs
        repeat: true
        running: pagesView.autoScrollDirection !== 0
        onTriggered: {
            const top = grid.originY
            const bottom = Math.max(top, grid.originY + grid.contentHeight - grid.height)
            grid.contentY = Math.max(top, Math.min(bottom, grid.contentY + pagesView.autoScrollDirection * Tokens.pageAutoScrollStep))
            pagesView.updateDropTarget()
        }
    }

    // the page under the pointer while dragging, with the count when it carries several
    Item {
        visible: pagesView.dragging
        width: pagesView.cellWidth * Tokens.pageDragGhostScale
        height: width * Tokens.pageFrameAspect
        x: pagesView.dragPoint.x - width / 2
        y: pagesView.dragPoint.y - height / 2
        opacity: Tokens.pageDragGhostOpacity
        readonly property var page: pagesView.dragging ? pagesView.canvas.pages[pagesView.dragSource] : null
        Rectangle {
            anchors.fill: parent
            radius: Tokens.pageThumbCorner
            color: parent.page ? parent.page.paper : "transparent"
            border.width: 1
            border.color: Tokens.pageOutline
        }
        Image {
            anchors.fill: parent
            anchors.margins: 1
            fillMode: Image.PreserveAspectFit
            verticalAlignment: Image.AlignBottom
            cache: false
            sourceSize.width: pagesView.dragThumbPx
            source: pagesView.dragThumbUrl
        }
        Rectangle {
            visible: pagesView.dragCarried.length > 1
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: -Tokens.pageBadgeInset
            width: Math.max(height, countText.implicitWidth + 2 * Tokens.pageBadgeInset)
            height: Tokens.pageBadgeSize + Tokens.pageBadgeInset
            radius: height / 2
            color: Tokens.pageBadgeChecked
            Text {
                id: countText
                anchors.centerIn: parent
                text: pagesView.dragCarried.length
                color: Tokens.iconOnPageBadge
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelMediumSize
                font.weight: Tokens.labelLargeWeight
            }
        }
    }

    // --- one page's menu: select mode's bar for a single page
    function openPageMenu(cell, pointX, pointY) {
        if (controller.active)
            return
        pageMenu.pagenum = cell.index
        pageMenu.openAt(cell, pointX, pointY)
    }
    MenuPopup {
        id: pageMenu
        canvas: pagesView.canvas
        property int pagenum: -1
        groups: pagenum >= 0 ? [[
            { text: qsTr("Duplicate Page"), icon: "ic_menu_duplicate", onTriggered: () => pagesView.controller.duplicatePages([pageMenu.pagenum]) }
        ], [
            { text: qsTr("Export PDF"), icon: "ic_menu_pdf", onTriggered: () => pagesView.controller.exportPages(0, [pageMenu.pagenum]) },
            { text: qsTr("Export Notebook"), icon: "ic_menu_share", onTriggered: () => pagesView.controller.exportPages(1, [pageMenu.pagenum]) },
            { text: qsTr("Export PNG"), icon: "ic_menu_image", onTriggered: () => pagesView.controller.exportPages(2, [pageMenu.pagenum]) }
        ], [
            { text: qsTr("Delete Page"), icon: "ic_menu_discard", danger: true,
              onTriggered: () => pagesView.controller.deletePages([pageMenu.pagenum]) }
        ]] : []
    }
}

import QtQuick
import QtQuick.Templates as T
import Sumi

// The navigation bar, bottom left: the ugui status bar (MainWindow::createScribbleAreaWidget) as connected
//  floating toolbars, Hiki-style like the canvas toolbar.  Four segments, as the ugui bar's separators split it:
//  - history: Back / Forward over jumps (actionPrevious_View / actionNext_View; a jump is anything that
//    skips two or more pages, jumphistory.h);
//  - pages: Previous Page, the page readout "3 / 12" (tap it to type a page), Next Page - which appends a
//    page on the last one, with the append icon, as ugui's does - and Last Page;
//  - zoom: the zoom button (tap: Fit, fit width as the pinch snap; drag sideways: zoom; right click or long press: type a percent)
//    and the zoom readout (tap it to type a percent);
//  - time range: the clock button and, while on, the stroke times label (below).
// It takes the read-only page indicator's place: one control, as ugui had.  Disabled states are the core's
//  (the actions' enabled flags, set in MainWindow::refreshCommonUI); Last Page as ugui's (not on the last page).
// The readouts keep a fixed width (ui-floating-bar.md: a label sized to its text slides every button).
Row {
    id: bar

    required property SumiCanvas canvas

    visible: canvas.pageCount > 0
    spacing: Tokens.segmentGap

    readonly property bool onLastPage: canvas.currentPage >= canvas.pageCount
    readonly property int zoomPercent: Math.round(canvas.zoom * 100)

    CoreAction { id: backAction; canvas: bar.canvas; name: "actionPrevious_View" }
    CoreAction { id: forwardAction; canvas: bar.canvas; name: "actionNext_View" }
    CoreAction { id: prevPageAction; canvas: bar.canvas; name: "action_Previous_Page" }
    CoreAction { id: nextPageAction; canvas: bar.canvas; name: "action_Next_Page" }

    // --- the phone layout (docs/agent/qt-spike.md, "Phone layout") ---
    // Undo / Redo are the first segment (user decision 2026-12-11), their History panel stacked above the bar
    //  (Main.qml); then the pages without Last Page, the zoom readout alone while it fits, and More: Back,
    //  Forward, Last Page, Fit, the zoom field when the readout did not fit, Time Range, Whiteboard Info.
    property bool compact: false
    property HistoryPanel historyPanel: null
    property real availableWidth: Number.POSITIVE_INFINITY
    readonly property alias undoButton: navUndoButton
    readonly property bool full: !compact
    // counted from the tokens and the readouts' fixed widths, never from a pressed button's spring
    readonly property real compactBaseWidth: Tokens.toolbarWidthFor(2) + Tokens.segmentGap
        + Tokens.toolbarWidthFor(2) + Tokens.buttonSpacing + pageReadout.implicitWidth + Tokens.segmentGap
        + Tokens.toolbarWidthFor(1)
    readonly property bool compactZoomFits: compactBaseWidth + Tokens.segmentGap + 2 * Tokens.toolbarPaddingH
        + zoomReadout.implicitWidth <= availableWidth
    CoreAction { id: undoAction; canvas: bar.canvas; name: "actionUndo" }
    CoreAction { id: redoAction; canvas: bar.canvas; name: "actionRedo" }
    ToolbarSegment {
        visible: bar.compact
        joinRight: true
        HistoryButton {
            id: navUndoButton
            panel: bar.historyPanel
            icon: "ic_menu_undo"
            tooltip: undoAction.tooltip
            shortcut: undoAction.shortcut
            enabled: undoAction.enabled && bar.historyPanel !== null
            onClicked: undoAction.trigger()
        }
        HistoryButton {
            panel: bar.historyPanel
            icon: "ic_menu_redo"
            tooltip: redoAction.tooltip
            shortcut: redoAction.shortcut
            enabled: redoAction.enabled && bar.historyPanel !== null
            onClicked: redoAction.trigger()
        }
    }

    // history (tooltips: ugui's status bar words, translated by the core; keys from the actions)
    ToolbarSegment {
        visible: bar.full
        joinRight: true
        BarButton {
            icon: "ic_menu_back"
            tooltip: bar.canvas.translate("Back to Previous Location")
            shortcut: backAction.shortcut
            enabled: backAction.enabled
            onClicked: backAction.trigger()
        }
        BarButton {
            icon: "ic_menu_forward"
            tooltip: bar.canvas.translate("Forward to Next Location")
            shortcut: forwardAction.shortcut
            enabled: forwardAction.enabled
            onClicked: forwardAction.trigger()
        }
    }

    // pages
    ToolbarSegment {
        joinLeft: true
        joinRight: true
        BarButton {
            icon: "ic_menu_prev"
            tooltip: bar.canvas.translate("Previous Page")
            shortcut: prevPageAction.shortcut
            enabled: prevPageAction.enabled
            onClicked: prevPageAction.trigger()
        }
        Readout {
            id: pageReadout
            text: bar.canvas.currentPage + " / " + bar.canvas.pageCount
            editText: String(bar.canvas.currentPage)
            // as wide as the widest "N / N" this document can show, so it moves only when the count gains a digit
            widestText: String(bar.canvas.pageCount).replace(/\d/g, "8") + " / " + String(bar.canvas.pageCount).replace(/\d/g, "8")
            onEdited: typed => {
                const page = parseInt(typed)
                if (!isNaN(page))
                    bar.canvas.jumpToPage(Math.min(Math.max(page, 1), bar.canvas.pageCount) - 1)
            }
        }
        BarButton {
            // ID_NEXTPAGENEW: on the last page it appends one (only when this one has ink)
            icon: bar.onLastPage ? "ic_menu_append_page" : "ic_menu_next"
            tooltip: bar.canvas.translate("Next Page")
            shortcut: nextPageAction.shortcut
            enabled: nextPageAction.enabled
            onClicked: nextPageAction.trigger()
        }
        BarButton {
            visible: bar.full
            icon: "ic_menu_last_page"
            tooltip: bar.canvas.translate("Last Page")
            enabled: !bar.onLastPage
            onClicked: bar.canvas.goToLastPage()
        }
    }

    // zoom; on a phone the readout alone, while it fits and the time range is off
    readonly property bool timeRangeShown: canvas.timeRange !== ""
    ToolbarSegment {
        visible: bar.full || (bar.compactZoomFits && !bar.timeRangeShown)
        joinLeft: true
        joinRight: true
        BarButton {
            id: zoomButton
            visible: bar.full
            icon: "ic_menu_zoom"
            // ugui: "Zoom", and "Enter Zoom" for the right click
            tooltip: bar.canvas.translate("Zoom") + "\n" + bar.canvas.translate("Enter Zoom")
            hasSecondary: true
            hasDrag: true
            property real dragStartZoom: 1
            onClicked: bar.canvas.zoomFitWidth()
            onSecondaryClicked: zoomReadout.startEditing()
            onDragStarted: dragStartZoom = bar.canvas.zoom
            onDragged: dx => bar.canvas.dragZoom(dragStartZoom * Math.pow(Tokens.zoomDragBase, Tokens.zoomDragRate * dx))
            // ugui snaps on release (zoomCenter(getZoom(), true)): fit width when close to it
            onDragEnded: bar.canvas.setZoom(bar.canvas.zoom, true)
        }
        Readout {
            id: zoomReadout
            // "Fit" while letting go would snap to fit width (with FitHint over the canvas), via zoomChanged
            text: bar.canvas.fitHint ? bar.canvas.translate("Fit") : bar.zoomPercent + "%"
            editText: String(bar.zoomPercent)
            widestText: "8888%"
            // never snapped, and clamped rather than refused, as ugui's typed zoom
            onEdited: typed => {
                const percent = parseFloat(typed)
                if (!isNaN(percent))
                    bar.canvas.setZoom(percent / 100, false)
            }
        }
    }

    // time range (ugui's clock button and label): the first and last stroke times of the selection, else of
    //  the page, while it is on (displayTimeRange); detailed adds the page size and stroke counts.  ugui
    //  turns detailed on with Shift+click ("should do right click/long press"): here a right click or a long
    //  press, so touch reaches it too.  The label is MainWindow::timeRangeText's, the same as ugui's.
    //  On a phone it shows only while on (More turns it on and off), the label cut to the room left.
    ToolbarSegment {
        visible: bar.full || bar.timeRangeShown
        joinLeft: true
        joinRight: bar.whiteboardSession || bar.compact
        BarButton {
            icon: "ic_menu_clock"
            selected: bar.canvas.timeRangeMode > 0
            tooltip: bar.canvas.translate("Time Range")
            hasSecondary: true
            onClicked: bar.canvas.toggleTimeRange(false)
            onSecondaryClicked: bar.canvas.toggleTimeRange(true)
        }
        Item {
            visible: bar.canvas.timeRange !== ""
            readonly property real compactRoom: bar.availableWidth - bar.compactBaseWidth - Tokens.segmentGap
                - Tokens.toolbarWidthFor(1) - Tokens.buttonSpacing
            implicitWidth: bar.compact ? Math.max(0, Math.min(timeRangeLabel.implicitWidth + 2 * Tokens.navReadoutPaddingH, compactRoom))
                : timeRangeLabel.implicitWidth + 2 * Tokens.navReadoutPaddingH
            implicitHeight: Tokens.buttonSize
            Text {
                id: timeRangeLabel
                anchors.centerIn: parent
                width: bar.compact ? Math.min(implicitWidth, parent.width - 2 * Tokens.navReadoutPaddingH) : implicitWidth
                elide: Text.ElideRight
                text: bar.canvas.timeRange
                color: Tokens.navReadoutText
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
                font.features: { "tnum": 1 }
            }
        }
    }

    // whiteboard, while the document has a session (ugui turned its title button into a cloud): how many are
    //  connected; a tap opens Whiteboard Info (docs/agent/qt-spike.md "Whiteboard dialogs")
    readonly property int whiteboardState: canvas.whiteboardState
    readonly property bool whiteboardSession: whiteboardState !== 0
    readonly property int whiteboardUsers: (whiteboardState >> 8) & 255
    CoreAction { id: syncInfoAction; canvas: bar.canvas; name: "actionSyncInfo" }
    ToolbarSegment {
        visible: bar.whiteboardSession && bar.full
        joinLeft: true
        BarButton {
            icon: "ic_menu_people"
            tooltip: bar.canvas.translate("Whiteboard Info")
            onClicked: syncInfoAction.trigger()
        }
        Text {
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            rightPadding: Tokens.navReadoutPaddingH
            text: bar.whiteboardUsers
            color: Tokens.navReadoutText
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
            font.features: { "tnum": 1 }
        }
    }

    // the phone's More: what the wide bar has and the phone's does not
    ToolbarSegment {
        id: navMoreSegment
        visible: bar.compact
        joinLeft: true
        BarButton {
            id: navMoreButton
            icon: "ic_menu_overflow"
            tooltip: bar.canvas.translate("More Options")
            selected: navMoreMenu.visible
            onClicked: {
                if (navMoreMenu.visible)
                    navMoreMenu.close()
                else
                    navMoreMenu.openBelow(navMoreSegment, true, Tokens.toolbarMenuGap)
            }
        }
    }
    MenuPopup {
        id: navMoreMenu
        canvas: bar.canvas
        groups: [
            [ { action: "actionPrevious_View", icon: "ic_menu_back" },
              { action: "actionNext_View", icon: "ic_menu_forward" } ],
            [ { text: bar.canvas.translate("Last Page"), icon: "ic_menu_last_page", enabled: !bar.onLastPage,
                onTriggered: () => bar.canvas.goToLastPage() },
              // the zoom button's tap (fit width), the zoom shown beside it as the readout would
              { text: qsTr("Fit Width"), icon: "ic_menu_zoom", trailing: bar.zoomPercent + "%",
                onTriggered: () => bar.canvas.zoomFitWidth() } ],
            [ { text: bar.canvas.translate("Time Range"), icon: "ic_menu_clock",
                checked: bar.canvas.timeRangeMode > 0, onTriggered: () => bar.canvas.toggleTimeRange(false) },
              { text: bar.canvas.translate("Whiteboard Info") + " (" + bar.whiteboardUsers + ")",
                icon: "ic_menu_people", visible: bar.whiteboardSession, onTriggered: () => syncInfoAction.trigger() } ]
        ]
    }

    // a press anywhere else over the canvas while a readout is typed in drops the typing (Enter applies);
    //  the press still goes on to whatever is under it.  pressThrough: a pen or finger over the canvas is not
    //  delivered here but to the pane (SumiCanvas::paneAt skips this area), which reports it as canvasPressed
    MouseArea {
        readonly property bool pressThrough: true
        parent: bar.parent
        anchors.fill: parent
        enabled: pageReadout.editing || zoomReadout.editing
        onPressed: mouse => {
            for (const readout of [pageReadout, zoomReadout]) {
                if (readout.editing && !readout.contains(readout.mapFromItem(this, mouse.x, mouse.y)))
                    readout.stopEditing()
            }
            mouse.accepted = false
        }
    }
    Connections {
        target: bar.canvas
        function onCanvasPressed() {
            for (const readout of [pageReadout, zoomReadout]) {
                if (readout.editing)
                    readout.stopEditing()
            }
        }
    }

    // a number shown in the toolbar's content color; tapped, it becomes a field holding editText, selected.
    //  Enter applies (edited), Escape or a press elsewhere drops it.
    component Readout: Item {
        id: readout

        property string text: ""
        property string editText: ""
        property string widestText: text
        readonly property bool editing: field.visible
        signal edited(string typed)

        implicitWidth: Math.max(widest.advanceWidth, field.contentWidth) + 2 * Tokens.navReadoutPaddingH
        implicitHeight: Tokens.buttonSize

        function startEditing() {
            field.text = editText
            field.visible = true
            field.forceActiveFocus()
            field.selectAll()
        }
        function stopEditing() {
            field.visible = false
            field.focus = false
        }

        TextMetrics {
            id: widest
            text: readout.widestText
            font: label.font
        }

        // state layer, as a BarButton's
        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: Tokens.navReadoutText
            opacity: readout.editing ? 0 : tap.pressed ? Tokens.pressedStateOpacity
                : tap.containsMouse ? Tokens.hoverStateOpacity : 0
            Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
        }

        Text {
            id: label
            visible: !readout.editing
            anchors.centerIn: parent
            text: readout.text
            color: Tokens.navReadoutText
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
            font.features: { "tnum": 1 }
        }

        MouseArea {
            id: tap
            anchors.fill: parent
            hoverEnabled: true
            enabled: !readout.editing
            onClicked: readout.startEditing()
        }

        T.TextField {
            id: field
            visible: false
            anchors.fill: parent
            horizontalAlignment: TextInput.AlignHCenter
            verticalAlignment: TextInput.AlignVCenter
            color: Tokens.navFieldText
            selectionColor: Tokens.textSelection
            selectedTextColor: color
            cursorDelegate: TextCaret {}
            font: label.font
            selectByMouse: true
            // digits only; out of range values are clamped by the caller, not refused
            validator: RegularExpressionValidator { regularExpression: /\d{0,5}/ }
            background: Rectangle {
                radius: height / 2
                color: "transparent"
                border.width: Tokens.navFieldOutlineWidth
                border.color: Tokens.navFieldOutline
            }
            onAccepted: {
                const typed = text
                readout.stopEditing()
                readout.edited(typed)
            }
            Keys.onEscapePressed: readout.stopEditing()
            onActiveFocusChanged: if (!activeFocus) readout.stopEditing()
        }
    }
}

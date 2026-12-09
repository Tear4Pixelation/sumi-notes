import QtQuick
import QtQuick.Templates as T
import Sumi

// The navigation bar, bottom left: the ugui status bar (MainWindow::createScribbleAreaWidget) as connected
//  floating toolbars, Hiki-style like the canvas toolbar.  Three segments, as the ugui bar's separators split it:
//  - history: Back / Forward over jumps (actionPrevious_View / actionNext_View; a jump is anything that
//    skips two or more pages, jumphistory.h);
//  - pages: Previous Page, the page readout "3 / 12" (tap it to type a page), Next Page - which appends a
//    page on the last one, with the append icon, as ugui's does - and Last Page;
//  - zoom: the zoom button (tap: Reset Zoom; drag sideways: zoom; right click or long press: type a percent)
//    and the zoom readout (tap it to type a percent).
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
    CoreAction { id: resetZoomAction; canvas: bar.canvas; name: "actionReset_Zoom" }

    // history
    ToolbarSegment {
        joinRight: true
        BarButton {
            icon: "ic_menu_back"
            enabled: backAction.enabled
            onClicked: backAction.trigger()
        }
        BarButton {
            icon: "ic_menu_forward"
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
            enabled: nextPageAction.enabled
            onClicked: nextPageAction.trigger()
        }
        BarButton {
            icon: "ic_menu_last_page"
            enabled: !bar.onLastPage
            onClicked: bar.canvas.goToLastPage()
        }
    }

    // zoom
    ToolbarSegment {
        joinLeft: true
        joinRight: bar.whiteboardSession
        BarButton {
            id: zoomButton
            icon: "ic_menu_zoom"
            hasSecondary: true
            hasDrag: true
            property real dragStartZoom: 1
            onClicked: resetZoomAction.trigger()
            onSecondaryClicked: zoomReadout.startEditing()
            onDragStarted: dragStartZoom = bar.canvas.zoom
            onDragged: dx => bar.canvas.setZoom(dragStartZoom * Math.pow(Tokens.zoomDragBase, Tokens.zoomDragRate * dx), false)
            // ugui snaps on release (zoomCenter(getZoom(), true)): fit width when close to it
            onDragEnded: bar.canvas.setZoom(bar.canvas.zoom, true)
        }
        Readout {
            id: zoomReadout
            text: bar.zoomPercent + "%"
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

    // whiteboard, while the document has a session (ugui turned its title button into a cloud): how many are
    //  connected; a tap opens Whiteboard Info (docs/agent/qt-spike.md "Whiteboard dialogs")
    readonly property int whiteboardState: canvas.whiteboardState
    readonly property bool whiteboardSession: whiteboardState !== 0
    readonly property int whiteboardUsers: (whiteboardState >> 8) & 255
    CoreAction { id: syncInfoAction; canvas: bar.canvas; name: "actionSyncInfo" }
    ToolbarSegment {
        visible: bar.whiteboardSession
        joinLeft: true
        BarButton {
            icon: "ic_menu_people"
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

    // a press anywhere else over the canvas while a readout is typed in drops the typing (Enter applies);
    //  the press still goes on to whatever is under it
    MouseArea {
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
            color: Tokens.navReadoutText
            selectionColor: Tokens.selectedContainer
            selectedTextColor: Tokens.iconOnSelected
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

import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Templates as T
import Sumi

// Scan Document (the ugui ScanDialog, docs/agent/document-scanning.md): a photo of a page -> adjust its four
//  corners -> pick a filter on the flattened result -> Done, or Add More for the next page, which waits in a
//  review grid until the set is confirmed.  The core holds the set and does all the imaging (detection, warp,
//  enhance, thumbnails: ScanModel); it opens this dialog when the first photo arrives (canvas.scanStep) and
//  serves the images (image://scan/, ScanProvider).  Here: the corner drag with its magnifier, the filter
//  and rotation, the grid's selection, and the buttons, which call the ugui dialog's own steps.
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    // the session, read from the core whenever it changes it
    property int step: 0                 // 1 corners, 2 filter, 3 grid
    property int photoRevision: 0
    property int previewRevision: 0
    property int photoWidth: 1
    property int photoHeight: 1
    property var quad: []                // the corners in photo pixels, clockwise from the top left
    property int filter: 1
    property int pendingCount: 0
    property bool gridShown: false
    property bool asPage: false
    property var selected: []            // the grid's picked pages (indices), cleared whenever it is shown
    property int dragIndex: -1

    readonly property bool cornersStep: step === 1
    readonly property bool filterStep: step === 2
    readonly property bool gridStep: step === 3
    // from the corners, Back returns to the grid when there is one to return to
    readonly property bool backShown: filterStep || (cornersStep && pendingCount > 0)

    readonly property int wantedStep: canvas.scanStep
    readonly property int wantedRevision: canvas.scanRevision
    onWantedStepChanged: wantedStep !== 0 ? refresh() : close()
    onWantedRevisionChanged: if (wantedStep !== 0) refresh()

    function refresh() {
        const state = canvas.scanState()
        if (!state.step)
            return
        const enteringGrid = state.step === 3 && (step !== 3 || state.pendingCount !== pendingCount)
        step = state.step
        photoRevision = state.photoRevision
        previewRevision = state.previewRevision
        photoWidth = Math.max(1, state.photoWidth)
        photoHeight = Math.max(1, state.photoHeight)
        if (dragIndex < 0)
            quad = state.quad.map(corner => Qt.point(corner.x, corner.y))
        filter = state.filter
        pendingCount = state.pendingCount
        gridShown = state.gridShown
        asPage = state.asPage
        if (enteringGrid || step !== 3)
            selected = []
        if (!visible)
            open()
    }
    function toggleSelected(index) {
        const picked = selected.slice()
        const at = picked.indexOf(index)
        if (at >= 0)
            picked.splice(at, 1)
        else
            picked.push(index)
        selected = picked
    }
    // Next on the corners, Done on the filter step and the grid (the ugui bottom row's way forward)
    function forward() {
        if (cornersStep)
            canvas.scanNext()
        else if (filterStep || (gridStep && pendingCount > 0))
            canvas.scanDone()
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape
    width: Math.min(parent ? parent.width - 2 * Tokens.scanDialogInset : 0, Tokens.scanDialogMaxWidth)
    height: Math.min(parent ? parent.height - 2 * Tokens.scanDialogInset : 0, Tokens.scanDialogMaxHeight)
    padding: Tokens.scanDialogPadding

    // Escape or the cross while the core still has the set: drop every pending page, as ugui's Cancel
    onClosed: {
        if (canvas.scanStep !== 0)
            canvas.scanCancel()
        step = 0
        dragIndex = -1
    }

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dialog.visible && !dialog.canvas.cameraOpen
        onActivated: dialog.forward()
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: ColumnLayout {
        spacing: Tokens.scanSectionGap

        // Back and Cancel are navigation, not outcomes: a header around the title (the ugui layout)
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            IconButton {
                visible: dialog.backShown
                icon: "ic_menu_back"
                contentColor: Tokens.dialogText
                onClicked: dialog.canvas.scanBack()
            }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: Tokens.menuItemGap
                text: dialog.asPage ? qsTr("Scan Document as Page") : qsTr("Scan Document")
                color: Tokens.dialogTitle
                font.family: Tokens.titleFontFamily
                font.variableAxes: { "wght": Tokens.titleWeight }
                font.pixelSize: Tokens.dialogTitleSize
                elide: Text.ElideRight
            }
            IconButton {
                icon: "ic_menu_cancel"
                contentColor: Tokens.dialogText
                onClicked: dialog.close()
            }
        }

        // the corner step: the photo fitted on its own surface, the page outline and a handle per corner
        Rectangle {
            id: photoArea
            visible: dialog.cornersStep
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Tokens.scanImageCorner
            color: Tokens.scanBackdrop
            clip: true

            readonly property real imageScale: Math.max(0.001, Math.min(
                (width - 2 * Tokens.scanImageInset) / dialog.photoWidth,
                (height - 2 * Tokens.scanImageInset) / dialog.photoHeight))
            readonly property real originX: (width - dialog.photoWidth * imageScale) / 2
            readonly property real originY: (height - dialog.photoHeight * imageScale) / 2
            function toWidget(point) { return Qt.point(originX + point.x * imageScale, originY + point.y * imageScale) }
            readonly property var outlinePath: {
                const path = dialog.quad.map(corner => toWidget(corner))
                if (path.length > 0)
                    path.push(path[0])
                return path
            }
            // a press anywhere grabs the nearest corner, so the finger never has to land on the handle
            function nearestCorner(local) {
                let best = 0
                let bestDistance = Infinity
                for (let i = 0; i < dialog.quad.length; ++i) {
                    const handle = toWidget(dialog.quad[i])
                    const distance = Math.hypot(handle.x - local.x, handle.y - local.y)
                    if (distance < bestDistance) {
                        bestDistance = distance
                        best = i
                    }
                }
                return best
            }

            Image {
                id: photo
                x: photoArea.originX
                y: photoArea.originY
                width: dialog.photoWidth * photoArea.imageScale
                height: dialog.photoHeight * photoArea.imageScale
                source: dialog.cornersStep && dialog.photoRevision > 0 ? "image://scan/photo/" + dialog.photoRevision : ""
                asynchronous: false   // the core is single threaded: the provider runs on the GUI thread
                cache: true           // shared with the magnifier; every photo has its own revision
                smooth: true
                mipmap: true
            }

            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: Tokens.scanOutline
                    strokeWidth: Tokens.scanOutlineWidth
                    fillColor: "transparent"
                    PathPolyline { path: photoArea.outlinePath }
                }
            }

            Repeater {
                model: dialog.quad
                Rectangle {
                    required property var modelData
                    required property int index
                    readonly property point center: photoArea.toWidget(modelData)
                    x: center.x - Tokens.scanHandleRadius
                    y: center.y - Tokens.scanHandleRadius
                    width: 2 * Tokens.scanHandleRadius
                    height: width
                    radius: width / 2
                    color: Qt.alpha(Tokens.scanHandle, index === dialog.dragIndex ? 1 : Tokens.scanHandleRestOpacity)
                    border.width: Tokens.scanHandleBorder
                    border.color: Tokens.scanOutline
                }
            }

            // the magnifier while a corner is dragged, on the side away from it (the finger covers the corner)
            Rectangle {
                id: loupe
                visible: dialog.dragIndex >= 0
                readonly property point corner: dialog.dragIndex >= 0 ? dialog.quad[dialog.dragIndex] : Qt.point(0, 0)
                readonly property bool cornerOnRight: photoArea.toWidget(corner).x > photoArea.width / 2
                x: cornerOnRight ? Tokens.scanLoupeInset : photoArea.width - width - Tokens.scanLoupeInset
                y: Tokens.scanLoupeInset
                width: Tokens.scanLoupeSize
                height: width
                radius: Tokens.scanLoupeCorner
                color: Tokens.scanBackdrop
                clip: true
                Image {
                    source: loupe.visible ? photo.source : ""
                    cache: true
                    smooth: true
                    width: dialog.photoWidth * Tokens.scanLoupeZoom
                    height: dialog.photoHeight * Tokens.scanLoupeZoom
                    x: loupe.width / 2 - loupe.corner.x * Tokens.scanLoupeZoom
                    y: loupe.height / 2 - loupe.corner.y * Tokens.scanLoupeZoom
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: 2 * Tokens.scanLoupeCrossArm
                    height: Tokens.scanLoupeCrossWidth
                    color: Tokens.scanOutline
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: Tokens.scanLoupeCrossWidth
                    height: 2 * Tokens.scanLoupeCrossArm
                    color: Tokens.scanOutline
                }
                Rectangle {
                    anchors.fill: parent
                    radius: parent.radius
                    color: "transparent"
                    border.width: Tokens.scanLoupeCrossWidth
                    border.color: Tokens.scanOutline
                }
            }

            // relative, not absolute: the corner moves scanDragRatio of the pointer's travel from where it went
            //  down, so it never jumps to the pointer; a move that would fold the quad over is refused
            MouseArea {
                anchors.fill: parent
                preventStealing: true
                property point pressPoint
                property point cornerStart
                onPressed: mouse => {
                    if (dialog.quad.length !== 4)
                        return
                    pressPoint = Qt.point(mouse.x, mouse.y)
                    dialog.dragIndex = photoArea.nearestCorner(pressPoint)
                    cornerStart = dialog.quad[dialog.dragIndex]
                }
                onPositionChanged: mouse => {
                    if (dialog.dragIndex < 0)
                        return
                    const factor = Tokens.scanDragRatio / photoArea.imageScale
                    const moved = Qt.point(
                        Math.min(dialog.photoWidth, Math.max(0, cornerStart.x + (mouse.x - pressPoint.x) * factor)),
                        Math.min(dialog.photoHeight, Math.max(0, cornerStart.y + (mouse.y - pressPoint.y) * factor)))
                    const corners = dialog.quad.slice()
                    corners[dialog.dragIndex] = moved
                    if (dialog.canvas.scanQuadValid(corners))
                        dialog.quad = corners
                }
                onReleased: {
                    if (dialog.dragIndex < 0)
                        return
                    dialog.dragIndex = -1
                    dialog.canvas.scanSetQuad(dialog.quad)
                }
                onCanceled: {
                    dialog.dragIndex = -1
                    dialog.canvas.scanSetQuad(dialog.quad)
                }
            }
        }

        // the filter step: the flattened, enhanced result
        Rectangle {
            visible: dialog.filterStep
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Tokens.scanImageCorner
            color: Tokens.scanBackdrop
            clip: true
            Image {
                anchors.fill: parent
                anchors.margins: Tokens.scanImageInset
                fillMode: Image.PreserveAspectFit
                source: dialog.filterStep && dialog.previewRevision > 0 ? "image://scan/preview/" + dialog.previewRevision : ""
                asynchronous: false
                cache: false
                smooth: true
                mipmap: true
            }
        }

        // the review grid: every pending page in its slot, the floating bar over its corner
        Rectangle {
            visible: dialog.gridStep
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Tokens.scanImageCorner
            color: Tokens.scanBackdrop
            clip: true

            GridView {
                id: grid
                anchors.fill: parent
                anchors.margins: Tokens.scanCellPadding
                cellWidth: Tokens.scanThumbWidth + 2 * Tokens.scanCellPadding
                cellHeight: Tokens.scanThumbHeight + 2 * Tokens.scanCellPadding + Tokens.pageNumberHeight
                // room at the bottom so the last row can scroll clear of the floating bar
                bottomMargin: Tokens.toolbarHeight + 2 * Tokens.scanBarMargin
                boundsBehavior: Flickable.StopAtBounds
                model: dialog.gridStep ? dialog.pendingCount : 0
                delegate: ScanCell {}
            }

            Row {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Tokens.scanBarMargin
                spacing: Tokens.segmentGap

                ToolbarSegment {
                    joinRight: true
                    Item {
                        width: Tokens.scanCountLabelWidth
                        height: Tokens.buttonSize
                        Text {
                            anchors.fill: parent
                            anchors.leftMargin: Tokens.rowPaddingH
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            text: dialog.selected.length > 0 ? qsTr("%1 selected").arg(dialog.selected.length)
                                : dialog.pendingCount === 1 ? qsTr("1 page") : qsTr("%1 pages").arg(dialog.pendingCount)
                            color: Tokens.selectBarText
                            font.family: Tokens.fontFamily
                            font.pixelSize: Tokens.labelLargeSize
                            font.weight: Tokens.labelLargeWeight
                        }
                    }
                }
                // disabled rather than hidden, so the bar never changes shape
                ToolbarSegment {
                    joinLeft: true
                    BarButton {
                        icon: "ic_menu_editbox"   // Edit Corners
                        enabled: dialog.selected.length === 1
                        onClicked: dialog.canvas.scanEditPending(dialog.selected[0])
                    }
                    BarButton {
                        icon: "ic_menu_discard"   // Discard
                        danger: true
                        enabled: dialog.selected.length > 0
                        onClicked: dialog.canvas.scanDiscard(dialog.selected)
                    }
                }
            }
        }

        // the filter step's choices: the four filters as a connected group, and a quarter turn
        Row {
            visible: dialog.filterStep
            Layout.alignment: Qt.AlignHCenter
            spacing: Tokens.scanChoiceGroupGap

            Row {
                spacing: Tokens.segmentGap
                Repeater {
                    // the core's ScanFilter order: the index is the filter
                    model: [qsTr("Original"), qsTr("Color document"), qsTr("Greyscale"), qsTr("Black and white")]
                    ScanChoice {
                        required property string modelData
                        required property int index
                        text: modelData
                        selected: dialog.filter === index
                        first: index === 0
                        last: index === 3
                        onClicked: dialog.canvas.scanSetFilter(index)
                    }
                }
            }
            ScanChoice {
                text: qsTr("Rotate")
                iconName: "rotate_right"
                first: true
                last: true
                onClicked: dialog.canvas.scanRotate()
            }
        }

        // the ways forward only: Add More at the left, Next / Done at the right, space between (the ugui rule:
        //  a thumb reaching for Done cannot land on Add More)
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            DialogButton {
                visible: !dialog.cornersStep
                text: qsTr("Add More")
                onClicked: dialog.canvas.scanAddMore()
            }
            Item { Layout.fillWidth: true; height: 1 }
            DialogButton {
                text: dialog.cornersStep ? qsTr("Next") : qsTr("Done")
                enabled: !dialog.gridStep || dialog.pendingCount > 0
                onClicked: dialog.forward()
            }
        }
    }

    // a pending page: fitted into its slot, bottom aligned, its number under it; picked as the Pages view picks
    //  (check badge on every page, a ring on the picked ones)
    component ScanCell: Item {
        id: cell
        required property int index
        readonly property bool checked: dialog.selected.indexOf(index) >= 0
        width: grid.cellWidth
        height: grid.cellHeight

        Rectangle {
            anchors.fill: parent
            radius: Tokens.pageCellCorner
            color: Tokens.pageCellHover
            opacity: cellMouse.pressed ? Tokens.pressedStateOpacity : cellMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Item {
            id: slot
            x: Tokens.scanCellPadding
            y: Tokens.scanCellPadding
            width: Tokens.scanThumbWidth
            height: Tokens.scanThumbHeight
            Item {
                readonly property real fit: thumbnail.implicitWidth > 0
                    ? Math.min(slot.width / thumbnail.implicitWidth, slot.height / thumbnail.implicitHeight) : 1
                width: thumbnail.implicitWidth > 0 ? thumbnail.implicitWidth * fit : slot.width
                height: thumbnail.implicitWidth > 0 ? thumbnail.implicitHeight * fit : slot.height
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                Image {
                    id: thumbnail
                    anchors.fill: parent
                    asynchronous: false
                    cache: false
                    smooth: true
                    mipmap: true
                    // the revision changes with every edit of the set, so a redone or shifted page is never stale
                    source: "image://scan/thumb/" + cell.index + "/" + dialog.canvas.scanRevision
                }
                Rectangle {
                    anchors.fill: parent
                    color: "transparent"
                    border.width: 1
                    border.color: Tokens.pageOutline
                }
                Rectangle {
                    visible: cell.checked
                    anchors.fill: parent
                    anchors.margins: -Tokens.pageRingWidth
                    radius: Tokens.pageRingWidth
                    color: "transparent"
                    border.width: Tokens.pageRingWidth
                    border.color: Tokens.pageSelectedRing
                }
                Rectangle {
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
            anchors.top: slot.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: Tokens.pageNumberHeight
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: cell.index + 1
            color: cell.checked ? Tokens.pageSelectedRing : Tokens.pageNumber
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelMediumSize
            font.weight: Tokens.labelLargeWeight
        }
        MouseArea {
            id: cellMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: dialog.toggleSelected(cell.index)
        }
    }

    // one choice of a connected group: inner corners where it meets its neighbours, a full pill while picked
    //  (Settings' connected choices), with a check in front of the label while picked
    component ScanChoice: Item {
        id: choice
        property string text: ""
        property string iconName: ""
        property bool selected: false
        property bool first: false
        property bool last: false
        signal clicked()
        implicitWidth: choiceContent.implicitWidth + 2 * Tokens.choicePaddingH
        implicitHeight: Tokens.choiceHeight
        width: implicitWidth
        height: implicitHeight
        readonly property real outer: height / 2
        readonly property real startCorner: selected || first ? outer : Tokens.choiceInnerCorner
        readonly property real endCorner: selected || last ? outer : Tokens.choiceInnerCorner
        readonly property color contentColor: selected ? Tokens.textOnScanChoiceSelected : Tokens.textOnScanChoice

        Rectangle {
            anchors.fill: parent
            topLeftRadius: choice.startCorner
            bottomLeftRadius: choice.startCorner
            topRightRadius: choice.endCorner
            bottomRightRadius: choice.endCorner
            color: choice.selected ? Tokens.scanChoiceSelected : Tokens.scanChoice
            Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
        }
        Rectangle {
            anchors.fill: parent
            topLeftRadius: choice.startCorner
            bottomLeftRadius: choice.startCorner
            topRightRadius: choice.endCorner
            bottomRightRadius: choice.endCorner
            color: choice.contentColor
            opacity: choiceMouse.pressed ? Tokens.pressedStateOpacity : choiceMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Row {
            id: choiceContent
            anchors.centerIn: parent
            spacing: Tokens.menuIconLabelGap / 2
            Icon {
                visible: choice.selected || choice.iconName !== ""
                anchors.verticalCenter: parent.verticalCenter
                name: choice.iconName !== "" ? choice.iconName : "check"
                color: choice.contentColor
                size: Tokens.tagChipIconSize
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: choice.text
                color: choice.contentColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
        }
        MouseArea {
            id: choiceMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: choice.clicked()
        }
    }
}

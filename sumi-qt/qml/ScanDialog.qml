import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Templates as T
import Sumi

// Scan Document (docs/agent/document-scanning.md): capture a page -> review it (adjust the detected corners,
//  Retake or Done) -> the pages grid: every page scanned so far and an empty "+" page at the end, which
//  captures the next one (back to the review).  The grid's Done inserts the set as one undo step; its pages
//  can be discarded, reopened (Edit Corners) or turned, and the filter is picked there for the whole set.
//  The core holds the set and does all the imaging (detection, warp, enhance, thumbnails: ScanModel); it
//  opens this dialog when the first photo arrives (canvas.scanStep) and serves the images (image://scan/,
//  ScanProvider).  The capture itself is the core's: the camera dialog or file picker on desktop, the Take
//  Photo / Photo Library sheet on iOS, so a photo can arrive later, from outside this dialog.
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    // the session, read from the core whenever it changes it
    property int step: 0                 // 1 review a capture (its corners), 2 the pages grid
    property int photoRevision: 0
    property int photoWidth: 1
    property int photoHeight: 1
    property var quad: []                // the corners in photo pixels, clockwise from the top left
    // how far each side bows out (+) or in (-): top, right, bottom, left; 0 straight (a curved page)
    property var edgeBend: [0, 0, 0, 0]
    // where along each side its handle (the curve's peak) sits: 0 the middle, + toward the right/bottom end
    property var edgeShift: [0, 0, 0, 0]
    property int filter: 1
    // the core's ScanFilter order: the index is the filter
    readonly property var filterNames: [qsTr("Original"), qsTr("Color document"), qsTr("Greyscale"), qsTr("Black and white")]
    // the set's paper color: picked with the pipette (ulib imageenhance.h PaperColor), else automatic.  While
    //  pickingPaper a tap on the photo samples it instead of grabbing a corner
    property bool paperPicked: false
    property bool pickingPaper: false
    // the pipette's loupe: where the pointer is (photo pixels) while it is over the photo or pressed, and what
    //  a pick there would take ({color, radius} from the core, undefined off the photo)
    property point pickPoint: Qt.point(0, 0)
    property bool pickPointShown: false
    property var pickSample: undefined
    onPickingPaperChanged: pickPointShown = false
    function updatePickSample(point) {
        pickPoint = point
        pickSample = canvas.scanSamplePaper(point)
        pickPointShown = pickSample !== undefined
    }
    property int quarterTurns: 0         // the photo in hand: clockwise quarter turns its page will get
    readonly property bool feedbackOn: canvas.scanFeedback   // the Scan feedback setting
    property bool canReport: false       // a fresh detection is on screen
    property bool reported: false        // ... and it was saved with Detected badly
    property bool fromCamera: false      // the photo in hand was taken (Retake), else imported (Back)
    property int pendingCount: 0
    property int editIndex: -1           // reviewing a page reopened from the grid
    property bool asPage: false
    property var selected: []            // the grid's picked pages (indices), cleared whenever it is shown
    property int dragIndex: -1           // 0-3 a corner, 4-7 the handle of side dragIndex - 4
    property int previewTarget: -1       // Done on the review: the pending page about to be made (shown briefly)
    property int previewIndex: -1        // the page whose finished result is on screen now, -1 none
    property int previewRevision: 0

    readonly property bool cornersStep: step === 1
    readonly property bool gridStep: step === 2
    // from the review, Back returns to the grid without this photo when there is a grid to return to
    // The header's Back arrow returns to the grid without the photo.  An import has the same Back as its bottom
    // button, so only a camera photo (whose bottom button is Retake) needs the arrow
    readonly property bool backShown: cornersStep && pendingCount > 0 && fromCamera

    readonly property int wantedStep: canvas.scanStep
    readonly property int wantedRevision: canvas.scanRevision
    onWantedStepChanged: wantedStep !== 0 ? refresh() : close()
    onWantedRevisionChanged: if (wantedStep !== 0) refresh()

    function refresh() {
        const state = canvas.scanState()
        if (!state.step)
            return
        const enteringGrid = state.step === 2 && (step !== 2 || state.pendingCount !== pendingCount)
        step = state.step
        photoRevision = state.photoRevision
        photoWidth = Math.max(1, state.photoWidth)
        photoHeight = Math.max(1, state.photoHeight)
        if (dragIndex < 0) {
            quad = state.quad.map(corner => Qt.point(corner.x, corner.y))
            edgeBend = state.edgeBend ? state.edgeBend.slice() : [0, 0, 0, 0]
            edgeShift = state.edgeShift ? state.edgeShift.slice() : [0, 0, 0, 0]
        }
        filter = state.filter
        paperPicked = state.paperPicked
        if (state.step !== 1 || paperPicked)
            pickingPaper = false
        quarterTurns = state.quarterTurns
        fromCamera = state.fromCamera
        canReport = state.canReport
        reported = state.reported
        pendingCount = state.pendingCount
        editIndex = state.editIndex
        asPage = state.asPage
        if (enteringGrid || step !== 2)
            selected = []
        // the page just committed from the review: its finished result shows for a moment over the grid
        if (state.step === 2 && previewTarget >= 0 && previewTarget < pendingCount) {
            previewRevision = canvas.scanRevision
            previewIndex = previewTarget
            previewTarget = -1
            resultPreview.play()
        } else if (state.step !== 2) {
            previewIndex = -1
            resultPreview.stop()
        }
        if (!visible)
            open()
        // the grid always shows its end, so the "+" page is in view
        if (enteringGrid)
            Qt.callLater(grid.showEnd)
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
    // the review's left button: a camera photo is retaken, an import goes back to the grid, or cancels the scan
    // when there is no grid yet (nothing to go back to)
    function leftAction() {
        if (fromCamera)
            canvas.scanRetake()
        else if (pendingCount > 0)
            canvas.scanBack()
        else
            close()
    }
    // Done: the reviewed page joins the set (to the grid); on the grid, the set goes into the document
    function forward() {
        if (cornersStep)
            previewTarget = editIndex >= 0 ? editIndex : pendingCount
        if (cornersStep || (gridStep && pendingCount > 0))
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
        pickingPaper = false
        pickPointShown = false
        previewTarget = -1
        previewIndex = -1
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
                // the review names the page it is about, the grid the whole set
                text: dialog.cornersStep
                    ? qsTr("Page %1").arg(dialog.editIndex >= 0 ? dialog.editIndex + 1 : dialog.pendingCount + 1)
                    : dialog.asPage ? qsTr("Scan Document as Page") : qsTr("Scan Document")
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

            // the page's quarter turns are shown by turning the whole stage (photo, curved outline, the corner and side
            // handles, magnifier); an odd count swaps its sides so it still fills this area.  Nothing is re-rendered
            // (the result is made when the page is committed), and Qt maps a drag into the stage, so the corner and
            // side-handle math stays in photo space.
            Item {
                id: stage
                anchors.centerIn: parent
                readonly property bool sideways: dialog.quarterTurns % 2 === 1
                width: sideways ? photoArea.height : photoArea.width
                height: sideways ? photoArea.width : photoArea.height
                rotation: 90 * dialog.quarterTurns


                readonly property real imageScale: Math.max(0.001, Math.min(
                    (width - 2 * Tokens.scanImageInset) / dialog.photoWidth,
                    (height - 2 * Tokens.scanImageInset) / dialog.photoHeight))
                readonly property real originX: (width - dialog.photoWidth * imageScale) / 2
                readonly property real originY: (height - dialog.photoHeight * imageScale) / 2
                function toWidget(point) { return Qt.point(originX + point.x * imageScale, originY + point.y * imageScale) }
                // the outline with its curved sides and each side's handle, from the core (ulib's curve
                //  model), redone live while a corner or a side is dragged
                readonly property var outlinePath: dialog.quad.length === 4
                    ? dialog.canvas.scanOutline(dialog.quad, dialog.edgeBend, dialog.edgeShift)
                        .map(point => toWidget(point)) : []
                readonly property var edgeHandles: dialog.quad.length === 4
                    ? dialog.canvas.scanEdgeHandles(dialog.quad, dialog.edgeBend, dialog.edgeShift) : []
                // corners 0-3, then the side handles 4-7, all in photo pixels
                function handlePoint(index) { return index < 4 ? dialog.quad[index] : edgeHandles[index - 4] }
                function setEdgeCurve(edge, bend, shift) {
                    const bends = dialog.edgeBend.slice()
                    const shifts = dialog.edgeShift.slice()
                    bends[edge] = bend
                    shifts[edge] = shift
                    dialog.edgeBend = bends
                    dialog.edgeShift = shifts
                }
                function commitQuad() { dialog.canvas.scanSetQuad(dialog.quad, dialog.edgeBend, dialog.edgeShift) }
                // a press anywhere grabs the nearest handle, corner or side, so the finger never has to land on it
                function nearestHandle(local) {
                    let best = 0
                    let bestDistance = Infinity
                    for (let i = 0; i < dialog.quad.length + edgeHandles.length; ++i) {
                        const handle = toWidget(handlePoint(i))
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
                    x: stage.originX
                    y: stage.originY
                    width: dialog.photoWidth * stage.imageScale
                    height: dialog.photoHeight * stage.imageScale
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
                        PathPolyline { path: stage.outlinePath }
                    }
                }

                Repeater {
                    model: dialog.quad
                    Rectangle {
                        required property var modelData
                        required property int index
                        readonly property point center: stage.toWidget(modelData)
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

                // each side's handle: dragged anywhere, it bends the side through it (a curved page), its peak
                //  sliding along the side with it
                Repeater {
                    model: stage.edgeHandles
                    Rectangle {
                        required property var modelData
                        required property int index
                        readonly property point center: stage.toWidget(modelData)
                        x: center.x - Tokens.scanHandleRadius
                        y: center.y - Tokens.scanHandleRadius
                        width: 2 * Tokens.scanHandleRadius
                        height: width
                        radius: width / 2
                        color: Qt.alpha(Tokens.scanHandle, index + 4 === dialog.dragIndex ? 1 : Tokens.scanHandleRestOpacity)
                        border.width: Tokens.scanHandleBorder
                        border.color: Tokens.scanOutline
                        // a bar along the side, so it reads as "pull this side" rather than as another corner
                        Rectangle {
                            anchors.centerIn: parent
                            width: Tokens.scanEdgeHandleMarkLength
                            height: Tokens.scanEdgeHandleMarkWidth
                            radius: height / 2
                            color: Tokens.scanOutline
                            rotation: index % 2 === 0 ? 0 : 90
                        }
                    }
                }

                // the magnifier while a handle is dragged, on the side away from it (the finger covers the handle)
                Rectangle {
                    id: loupe
                    visible: dialog.dragIndex >= 0
                    readonly property point corner: dialog.dragIndex >= 0 ? stage.handlePoint(dialog.dragIndex) : Qt.point(0, 0)
                    readonly property bool cornerOnRight: stage.toWidget(corner).x > stage.width / 2
                    x: cornerOnRight ? Tokens.scanLoupeInset : stage.width - width - Tokens.scanLoupeInset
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
                    cursorShape: dialog.pickingPaper ? Qt.CrossCursor : Qt.ArrowCursor
                    // a mouse shows the pipette's loupe on hover; a finger, from the press
                    hoverEnabled: dialog.pickingPaper
                    property point pressPoint
                    property point cornerStart
                    // in photo pixels: the stage is not scaled, only turned, and Qt has already undone the turn
                    function photoPoint(mouse) {
                        return Qt.point((mouse.x - stage.originX) / stage.imageScale, (mouse.y - stage.originY) / stage.imageScale)
                    }
                    onPressed: mouse => {
                        // the pipette: the press shows the loupe, a drag moves it, the release picks - so the
                        //  spot can be seen before it counts, with the finger off it
                        if (dialog.pickingPaper) {
                            dialog.updatePickSample(photoPoint(mouse))
                            return
                        }
                        if (dialog.quad.length !== 4)
                            return
                        pressPoint = Qt.point(mouse.x, mouse.y)
                        dialog.dragIndex = stage.nearestHandle(pressPoint)
                        cornerStart = stage.handlePoint(dialog.dragIndex)
                    }
                    onPositionChanged: mouse => {
                        if (dialog.pickingPaper) {
                            dialog.updatePickSample(photoPoint(mouse))
                            return
                        }
                        if (dialog.dragIndex < 0)
                            return
                        const factor = Tokens.scanDragRatio / stage.imageScale
                        const moved = Qt.point(
                            Math.min(dialog.photoWidth, Math.max(0, cornerStart.x + (mouse.x - pressPoint.x) * factor)),
                            Math.min(dialog.photoHeight, Math.max(0, cornerStart.y + (mouse.y - pressPoint.y) * factor)))
                        // a side's handle follows the pointer: the core turns the point into the side's bend
                        //  (across) and shift (along), clamped; past the photo's horizon it stays where it was
                        if (dialog.dragIndex >= 4) {
                            const edge = dialog.dragIndex - 4
                            const curve = dialog.canvas.scanEdgeHandleFor(dialog.quad, edge, moved)
                            if (curve !== undefined)
                                stage.setEdgeCurve(edge, curve.x, curve.y)
                            return
                        }
                        const corners = dialog.quad.slice()
                        corners[dialog.dragIndex] = moved
                        if (dialog.canvas.scanQuadValid(corners))
                            dialog.quad = corners
                    }
                    onReleased: mouse => {
                        // off the photo nothing is picked and the pipette stays armed
                        if (dialog.pickingPaper) {
                            if (dialog.canvas.scanPickPaper(photoPoint(mouse)) || !containsMouse)
                                dialog.pickPointShown = false
                            return
                        }
                        if (dialog.dragIndex < 0)
                            return
                        dialog.dragIndex = -1
                        stage.commitQuad()
                    }
                    onExited: if (!pressed) dialog.pickPointShown = false
                    onCanceled: {
                        dialog.pickPointShown = false
                        if (dialog.dragIndex < 0)
                            return
                        dialog.dragIndex = -1
                        stage.commitQuad()
                    }
                }

                // a bent side's reset: a small chip just inside its handle (an undo arrow) that makes the side
                //  straight and its handle centred again; above the drag area, so a tap on it is not a drag
                Repeater {
                    model: stage.edgeHandles
                    T.Button {
                        id: straightenButton
                        required property var modelData
                        required property int index
                        readonly property point handle: stage.toWidget(modelData)
                        // inward: toward the opposite side's handle
                        readonly property point opposite: stage.edgeHandles.length === 4
                            ? stage.toWidget(stage.edgeHandles[(index + 2) % 4]) : handle
                        readonly property real inwardLength: Math.max(1, Math.hypot(opposite.x - handle.x, opposite.y - handle.y))
                        readonly property real offset: Tokens.scanHandleRadius + Tokens.scanEdgeResetGap + width / 2
                        visible: dialog.dragIndex < 0 && !dialog.pickingPaper && (dialog.edgeBend[index] !== 0 || dialog.edgeShift[index] !== 0)
                        width: Tokens.scanEdgeResetSize
                        height: width
                        x: handle.x + (opposite.x - handle.x) / inwardLength * offset - width / 2
                        y: handle.y + (opposite.y - handle.y) / inwardLength * offset - height / 2
                        Accessible.name: qsTr("Reset this side")
                        onClicked: {
                            stage.setEdgeCurve(index, 0, 0)
                            stage.commitQuad()
                        }
                        background: Rectangle {
                            radius: width / 2
                            color: straightenButton.pressed ? Tokens.scanEdgeResetPressed : Tokens.scanEdgeReset
                            border.width: Tokens.scanHandleBorder
                            border.color: Tokens.scanOutline
                        }
                        contentItem: Item {
                            Icon {
                                anchors.centerIn: parent
                                name: "ic_menu_undo"
                                size: Tokens.scanEdgeResetIconSize
                                color: Tokens.scanEdgeResetIcon
                            }
                        }
                    }
                }
            }

            // The pipette's loupe: the photo magnified around the pointer, a square on the exact area sampled,
            //  and a ring in the color a pick there would take, live.  Above the pointer so the finger never
            //  covers it (below when there is no room), and outside the turned stage so "above" is on screen;
            //  the photo inside is turned to match the stage
            Item {
                id: pickLoupe
                visible: dialog.pickingPaper && dialog.pickPointShown
                readonly property point pointer: visible
                    ? stage.mapToItem(photoArea, stage.toWidget(dialog.pickPoint)) : Qt.point(0, 0)
                readonly property real wanted: pointer.y - Tokens.scanPickLoupeGap - height
                width: Tokens.scanLoupeSize
                height: width
                x: Math.max(Tokens.scanLoupeInset, Math.min(photoArea.width - width - Tokens.scanLoupeInset,
                                                             pointer.x - width / 2))
                y: wanted >= Tokens.scanLoupeInset ? wanted : pointer.y + Tokens.scanPickLoupeGap
                // the ring, in the sampled color
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.scanLoupeCorner
                    color: dialog.pickSample !== undefined ? dialog.pickSample.color : Tokens.scanBackdrop
                }
                Rectangle {
                    id: pickLens
                    anchors.fill: parent
                    anchors.margins: Tokens.scanPickLoupeRing
                    radius: Math.max(0, Tokens.scanLoupeCorner - Tokens.scanPickLoupeRing)
                    color: Tokens.scanBackdrop
                    clip: true
                    // the pick point at the lens's center, the photo turned as the stage is
                    Item {
                        x: pickLens.width / 2
                        y: pickLens.height / 2
                        rotation: 90 * dialog.quarterTurns
                        Image {
                            source: pickLoupe.visible ? photo.source : ""
                            cache: true
                            smooth: true
                            width: dialog.photoWidth * Tokens.scanLoupeZoom
                            height: dialog.photoHeight * Tokens.scanLoupeZoom
                            x: -dialog.pickPoint.x * Tokens.scanLoupeZoom
                            y: -dialog.pickPoint.y * Tokens.scanLoupeZoom
                        }
                    }
                    // the area the median is taken over
                    Rectangle {
                        anchors.centerIn: parent
                        readonly property int sampleRadius: dialog.pickSample !== undefined ? dialog.pickSample.radius : 0
                        width: (2 * sampleRadius + 1) * Tokens.scanLoupeZoom
                        height: width
                        color: "transparent"
                        border.width: Tokens.scanLoupeCrossWidth
                        border.color: Tokens.scanOutline
                    }
                }
                // a thin outline round the ring, so a ring the color of the backdrop or the photo still shows
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.scanLoupeCorner
                    color: "transparent"
                    border.width: Tokens.scanLoupeCrossWidth
                    border.color: Tokens.scanOutline
                }
            }

            // what the pipette wants, just above the photo area's bottom edge while it is armed
            Rectangle {
                visible: dialog.pickingPaper
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Tokens.scanHintMargin
                width: Math.min(hintLabel.implicitWidth + 2 * Tokens.tagChipPaddingH,
                                parent.width - 2 * Tokens.scanHintMargin)
                height: Tokens.tagChipHeight
                radius: height / 2
                color: Tokens.scanHint
                Text {
                    id: hintLabel
                    anchors.fill: parent
                    anchors.leftMargin: Tokens.tagChipPaddingH
                    anchors.rightMargin: Tokens.tagChipPaddingH
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: qsTr("Tap the page background")
                    color: Tokens.textOnScanHint
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.labelLargeSize
                    font.weight: Tokens.labelLargeWeight
                }
            }

            // Rotate, on a floating bar over the corner as the grid's: it turns the page in hand.  Hidden while
            //  the pipette is armed - the hint chip needs the room on a phone, and a turn then is a stray tap
            Row {
                visible: !dialog.pickingPaper
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Tokens.scanBarMargin
                ToolbarSegment {
                    BarButton {
                        icon: "rotate_right"      // a quarter turn clockwise
                        onClicked: dialog.canvas.scanRotate([])
                    }
                }
            }
        }

        // the pages grid: every pending page in its slot and the "+" page after them, the floating bar over
        //  its corner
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
                // the pending pages, then the "+" page
                model: dialog.gridStep ? dialog.pendingCount + 1 : 0
                delegate: Loader {
                    required property int index
                    sourceComponent: index < dialog.pendingCount ? scanCell : addCell
                }
                function showEnd() {
                    forceLayout()
                    positionViewAtEnd()
                }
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
                        icon: "rotate_right"      // a quarter turn clockwise
                        enabled: dialog.selected.length > 0
                        onClicked: dialog.canvas.scanRotate(dialog.selected)
                    }
                    BarButton {
                        icon: "ic_menu_discard"   // Discard
                        danger: true
                        enabled: dialog.selected.length > 0
                        onClicked: dialog.canvas.scanDiscard(dialog.selected)
                    }
                }
            }

            // the result preview: the page just made (rectified, flattened, filtered, turned) eases in over the
            //  grid, stays a moment and fades away.  It takes no input and Done needs no wait: the grid under it
            //  is live, and the preview ends early when its page is gone or the step changes
            Item {
                id: resultPreview
                anchors.fill: parent
                visible: opacity > 0
                opacity: 0
                enabled: false
                function play() {
                    previewAnimation.restart()
                }
                function stop() {
                    previewAnimation.stop()
                    opacity = 0
                }
                Rectangle {
                    anchors.fill: parent
                    color: Tokens.scanBackdrop
                }
                Image {
                    id: previewImage
                    anchors.centerIn: parent
                    readonly property real fit: implicitWidth > 0 ? Math.min(
                        parent.width * Tokens.scanPreviewInset / implicitWidth,
                        parent.height * Tokens.scanPreviewInset / implicitHeight) : 1
                    width: implicitWidth * fit
                    height: implicitHeight * fit
                    asynchronous: false
                    cache: false
                    smooth: true
                    mipmap: true
                    // scaled by the provider to what it shows, so a 12 MP result is not held at full size
                    sourceSize: Qt.size(parent.width * Tokens.scanPreviewInset * 2, parent.height * Tokens.scanPreviewInset * 2)
                    source: dialog.previewIndex >= 0
                        ? "image://scan/result/" + dialog.previewIndex + "/" + dialog.previewRevision : ""
                    transform: Scale {
                        id: previewScale
                        origin.x: previewImage.width / 2
                        origin.y: previewImage.height / 2
                        xScale: 1
                        yScale: xScale
                    }
                    Rectangle {
                        anchors.fill: parent
                        color: "transparent"
                        border.width: 1
                        border.color: Tokens.pageOutline
                    }
                }
                SequentialAnimation {
                    id: previewAnimation
                    ParallelAnimation {
                        NumberAnimation {
                            target: resultPreview; property: "opacity"; to: 1
                            duration: Tokens.scanPreviewInDuration; easing.type: Easing.OutCubic
                        }
                        NumberAnimation {
                            target: previewScale; property: "xScale"
                            from: Tokens.scanPreviewStartScale; to: 1
                            duration: Tokens.scanPreviewInDuration; easing.type: Easing.OutCubic
                        }
                    }
                    PauseAnimation { duration: Tokens.scanPreviewHoldDuration }
                    NumberAnimation {
                        target: resultPreview; property: "opacity"; to: 0
                        duration: Tokens.scanPreviewOutDuration; easing.type: Easing.InCubic
                    }
                    ScriptAction { script: dialog.previewIndex = -1 }
                }
                // a backdrop under the page so the grid does not show through it
                z: 1
            }
        }

        // the set's filter, a connected group under the grid and the review: every page gets it, and the next
        //  photos take it (a set is nearly always one kind of paper).  On the review it is the photo in hand
        //  that changes now; the other pages follow once it is done
        // Where the group does not fit beside the pipette (a phone), it is one drop-down showing the filter in
        //  use.  The group is measured even while the drop-down shows (laid out at zero width, transparent), so
        //  the choice between them does not depend on itself; the room for a check is added, as the widest the
        //  group gets is with the check on its longest label.
        Item {
            id: filterRow
            visible: dialog.gridStep || dialog.cornersStep
            Layout.fillWidth: true
            implicitHeight: Tokens.choiceHeight
            readonly property bool filtersEnabled: dialog.cornersStep || dialog.pendingCount > 0
            readonly property bool compact: choicesRow.implicitWidth + Tokens.tagChipIconSize + Tokens.menuIconLabelGap
                + Tokens.scanPaperButtonGap + paperButton.width > width

            Row {
                anchors.centerIn: parent
                spacing: Tokens.scanPaperButtonGap
                Item {
                    width: filterRow.compact ? 0 : choicesRow.implicitWidth
                    height: choicesRow.implicitHeight
                    opacity: filterRow.compact ? 0 : 1
                    enabled: !filterRow.compact
                    Row {
                        id: choicesRow
                        spacing: Tokens.segmentGap
                        Repeater {
                            model: dialog.filterNames
                            ScanChoice {
                                required property string modelData
                                required property int index
                                text: modelData
                                selected: dialog.filter === index
                                first: index === 0
                                last: index === dialog.filterNames.length - 1
                                enabled: filterRow.filtersEnabled
                                opacity: enabled ? 1 : Tokens.disabledContentOpacity
                                onClicked: dialog.canvas.scanSetFilter(index)
                            }
                        }
                    }
                }
                ScanChoice {
                    id: filterDropdown
                    visible: filterRow.compact
                    text: dialog.filterNames[dialog.filter] || ""
                    trailingIconName: "expand_more"
                    first: true
                    last: true
                    enabled: filterRow.filtersEnabled
                    opacity: enabled ? 1 : Tokens.disabledContentOpacity
                    Accessible.name: qsTr("Filter")
                    onClicked: filterMenu.openBelow(filterDropdown)
                }
                // the pipette: tap it, then the paper on the photo.  Once picked it is a cross, back to automatic.
                //  Picking needs the photo, so only on the review; the cross works on the grid too
                ScanChoice {
                    id: paperButton
                    iconName: dialog.paperPicked ? "ic_menu_cancel" : "colorize"
                    selected: dialog.pickingPaper
                    first: true
                    last: true
                    enabled: dialog.cornersStep || dialog.paperPicked
                    opacity: enabled ? 1 : Tokens.disabledContentOpacity
                    Accessible.name: dialog.paperPicked ? qsTr("Automatic paper color") : qsTr("Pick the paper color")
                    onClicked: {
                        if (dialog.paperPicked) {
                            dialog.pickingPaper = false
                            dialog.canvas.scanClearPaper()
                        } else
                            dialog.pickingPaper = !dialog.pickingPaper
                    }
                }
            }
        }

        MenuPopup {
            id: filterMenu
            canvas: dialog.canvas
            groups: [dialog.filterNames.map((name, index) => ({
                text: name,
                checked: () => dialog.filter === index,
                onTriggered: () => dialog.canvas.scanSetFilter(index)
            }))]
        }

        // Retake at the left (the review only), Done at the right, space between (the ugui rule: a thumb
        //  reaching for Done cannot land on the other one)
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            DialogButton {
                visible: dialog.cornersStep
                text: dialog.fromCamera ? qsTr("Retake") : qsTr("Back")
                onClicked: dialog.leftAction()
            }
            Item { Layout.fillWidth: true; height: 1 }
            // scan feedback (Settings > Advanced > Expert): saves this photo and its corners for the developer
            DialogButton {
                visible: dialog.cornersStep && dialog.feedbackOn && dialog.canReport
                text: qsTr("Detected badly")
                enabled: !dialog.reported
                onClicked: dialog.canvas.scanReportDetectedBadly()
            }
            Item { Layout.fillWidth: true; height: 1; visible: dialog.cornersStep && dialog.feedbackOn && dialog.canReport }
            DialogButton {
                text: qsTr("Done")
                enabled: dialog.cornersStep || dialog.pendingCount > 0
                onClicked: dialog.forward()
            }
        }
    }

    // the grid's cells, picked by the Loader delegate: a pending page, or the "+" page after the set
    Component {
        id: scanCell
        ScanCell { index: parent ? parent.index : 0 }
    }
    Component {
        id: addCell
        AddCell {}
    }

    // a pending page: fitted into its slot, bottom aligned, its number under it; picked as the Pages view picks
    //  (check badge on every page, a ring on the picked ones)
    component ScanCell: Item {
        id: cell
        property int index: 0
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

    // the "+" page: a well filling a page slot with "+" in it and its label where a number would be; a tap
    //  captures the next page (camera dialog, file picker, the iOS sheet), whose review follows
    component AddCell: Item {
        id: addPage
        width: grid.cellWidth
        height: grid.cellHeight

        Rectangle {
            anchors.fill: parent
            radius: Tokens.pageCellCorner
            color: Tokens.pageCellHover
            opacity: addMouse.pressed ? Tokens.pressedStateOpacity : addMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Rectangle {
            id: addWell
            x: Tokens.scanCellPadding
            y: Tokens.scanCellPadding
            width: Tokens.scanThumbWidth
            height: Tokens.scanThumbHeight
            radius: Tokens.scanAddCorner
            color: Tokens.scanAddPage
            Icon {
                anchors.centerIn: parent
                name: "ic_menu_plus"
                size: Tokens.scanAddIconSize
                color: Tokens.iconOnScanAddPage
            }
        }
        Text {
            anchors.top: addWell.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: Tokens.pageNumberHeight
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Scan page")
            color: Tokens.pageNumber
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelMediumSize
            font.weight: Tokens.labelLargeWeight
        }
        MouseArea {
            id: addMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: dialog.canvas.scanAddMore()
        }
    }

    // one choice of a connected group: inner corners where it meets its neighbours, a full pill while picked
    //  (Settings' connected choices), with a check in front of the label while picked
    component ScanChoice: Item {
        id: choice
        property string text: ""
        property string iconName: ""
        property string trailingIconName: ""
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
                visible: choice.text !== ""   // an icon-only choice (the pipette) has no gap after its icon
                anchors.verticalCenter: parent.verticalCenter
                text: choice.text
                color: choice.contentColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
            // after the label: the drop-down's arrow
            Icon {
                visible: choice.trailingIconName !== ""
                anchors.verticalCenter: parent.verticalCenter
                name: choice.trailingIconName
                color: choice.contentColor
                size: Tokens.tagChipIconSize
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

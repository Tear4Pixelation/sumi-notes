import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Templates as T
import Sumi

// The crop dialog (the ugui ImageCropDialog, docs/agent/screenshot.md): the selection popup's Screenshot
//  (Copy, Share or Add to page) and Edit Image (Apply).  The core holds the pixels and makes the result: it
//  asks for the dialog (canvas.cropKind), serves the image (image://crop/, CropProvider), cuts the outline
//  (cropOutline, the roundedOutline the result is masked with) and accepts through finishCrop, which runs
//  ImageCropDialog's own accept - so the result, the kept original (__croporig) and the one undo step match.
//  Here: the crop interaction (rectangle handles, polygon points, corner radius) and the layer toggles.
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    // the session, read from the core at each open; shapes are in pixels of the image
    property int kind: 0                 // 1 Screenshot, 2 Edit Image
    property bool hasBackground: false   // Keep white is offered
    property int layers: 0               // SumiHost::CropLayer bits the screenshot is rendered with
    property int imageWidth: 1
    property int imageHeight: 1
    property int minCropPx: 1
    property int shapeKind: 0            // 0 rectangle, 1 polygon
    property rect cropRect: Qt.rect(0, 0, 1, 1)
    property var points: []              // the polygon, in placing order; kept while the rectangle is picked
    property real radius: 0
    property int dragIndex: -1
    property var outline: []             // the rounded outline the result is cut along
    property bool accepting: false

    readonly property bool screenshot: kind === 1
    readonly property bool shapeValid: shapeKind === 0 ? cropRect.width > 0 && cropRect.height > 0 : points.length >= 3
    // rectangle: its corners clockwise from the top left; polygon: its points
    readonly property var corners: shapeKind === 0
        ? [Qt.point(cropRect.x, cropRect.y), Qt.point(cropRect.x + cropRect.width, cropRect.y),
           Qt.point(cropRect.x + cropRect.width, cropRect.y + cropRect.height), Qt.point(cropRect.x, cropRect.y + cropRect.height)]
        : points
    // the radius at which the shape's shorter side is all corner: the slider's full scale
    readonly property real maxRadius: {
        if (corners.length < 3)
            return Math.min(imageWidth, imageHeight) / 2
        let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity
        for (const corner of corners) {
            left = Math.min(left, corner.x); right = Math.max(right, corner.x)
            top = Math.min(top, corner.y); bottom = Math.max(bottom, corner.y)
        }
        return Math.max(1, Math.min(right - left, bottom - top) / 2)
    }
    readonly property string hint: shapeKind === 0 ? qsTr("Drag the corners")
        : points.length < 3 ? qsTr("Tap to place points") : qsTr("Drag a point, tap to add")

    readonly property int wantedKind: canvas.cropKind
    onWantedKindChanged: wantedKind !== 0 ? start() : close()

    function start() {
        const state = canvas.cropState()
        if (!state.kind)
            return
        kind = state.kind
        hasBackground = state.hasBackground
        layers = state.layers
        imageWidth = Math.max(1, state.width)
        imageHeight = Math.max(1, state.height)
        minCropPx = state.minCropPx
        shapeKind = state.shapeKind
        cropRect = state.rect
        points = state.points.map(point => Qt.point(point.x, point.y))
        radius = state.radius
        dragIndex = -1
        accepting = false
        updateOutline()
        open()
    }
    function updateOutline() {
        outline = shapeValid ? canvas.cropOutline(shapeKind, cropRect, points, radius,
            Math.max(0.25, 1 / imageArea.imageScale)) : []
    }
    function setShapeKind(newKind) {
        shapeKind = newKind
        dragIndex = -1
        updateOutline()
    }
    function removeLastPoint() {
        points = points.slice(0, -1)
        updateOutline()
    }
    function toggleLayer(bit) {
        layers = layers ^ bit
        canvas.setCropLayers(layers)  // rendered again at the same size: the crop stays where it is
    }
    // choice: 1 Copy, 2 Add to page, 3 Share, 4 Apply (ImageCropDialog::Choice)
    function accept(choice) {
        if (!shapeValid)
            return
        accepting = true
        canvas.finishCrop(choice, shapeKind, cropRect, points, radius)
        close()
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape
    width: Math.min(parent ? parent.width - 2 * Tokens.cropDialogInset : 0, Tokens.cropDialogMaxWidth)
    height: Math.min(parent ? parent.height - 2 * Tokens.cropDialogInset : 0, Tokens.cropDialogMaxHeight)
    padding: Tokens.cropDialogPadding

    onClosed: {
        if (!accepting)
            canvas.cancelCrop()
        accepting = false
        kind = 0
    }

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dialog.visible
        onActivated: dialog.accept(dialog.screenshot ? 2 : 4)  // Add to page / Apply, as ugui's Enter
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: ColumnLayout {
        spacing: Tokens.cropSectionGap

        // close and title on the left, the choices on the right
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            IconButton {
                icon: "ic_menu_cancel"
                contentColor: Tokens.dialogText
                tooltip: dialog.canvas.translate("Cancel")
                onClicked: dialog.close()
            }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: Tokens.menuItemGap
                text: dialog.screenshot ? qsTr("Screenshot") : qsTr("Edit image")
                color: Tokens.dialogTitle
                font.family: Tokens.titleFontFamily
                font.variableAxes: { "wght": Tokens.titleWeight }
                font.pixelSize: Tokens.dialogTitleSize
                elide: Text.ElideRight
            }
            DialogButton {
                visible: dialog.screenshot
                text: qsTr("Copy")
                enabled: dialog.shapeValid
                onClicked: dialog.accept(1)
            }
            DialogButton {
                visible: dialog.screenshot
                text: qsTr("Share")
                enabled: dialog.shapeValid
                onClicked: dialog.accept(3)
            }
            DialogButton {
                visible: dialog.screenshot
                text: qsTr("Add to page")
                enabled: dialog.shapeValid
                onClicked: dialog.accept(2)
            }
            DialogButton {
                visible: !dialog.screenshot
                text: qsTr("Apply")
                enabled: dialog.shapeValid
                onClicked: dialog.accept(4)
            }
        }

        // the image, centered and fitted (never past cropMaxZoom), on paper; what the shape cuts away shaded
        Rectangle {
            id: imageArea
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Tokens.cropImageCorner
            color: Tokens.cropBackdrop
            clip: true

            readonly property real imageScale: Math.max(0.001, Math.min(Tokens.cropMaxZoom,
                (width - 2 * Tokens.cropImageInset) / dialog.imageWidth,
                (height - 2 * Tokens.cropImageInset) / dialog.imageHeight))
            readonly property real originX: (width - dialog.imageWidth * imageScale) / 2
            readonly property real originY: (height - dialog.imageHeight * imageScale) / 2
            onImageScaleChanged: dialog.updateOutline()  // the outline's segment length follows the zoom

            function toWidget(point) { return Qt.point(originX + point.x * imageScale, originY + point.y * imageScale) }
            function toImage(point) { return Qt.point((point.x - originX) / imageScale, (point.y - originY) / imageScale) }
            function clampToImage(point) {
                return Qt.point(Math.min(dialog.imageWidth, Math.max(0, point.x)),
                    Math.min(dialog.imageHeight, Math.max(0, point.y)))
            }
            readonly property bool closed: dialog.shapeKind === 0 || dialog.points.length >= 3
            readonly property var imageRectPath: [Qt.point(originX, originY),
                Qt.point(originX + dialog.imageWidth * imageScale, originY),
                Qt.point(originX + dialog.imageWidth * imageScale, originY + dialog.imageHeight * imageScale),
                Qt.point(originX, originY + dialog.imageHeight * imageScale), Qt.point(originX, originY)]
            readonly property var outlinePath: {
                const path = dialog.outline.map(point => toWidget(point))
                if (path.length > 0)
                    path.push(path[0])
                return path
            }
            // two points of a polygon still being placed: the edge between them
            readonly property var openPath: dialog.shapeKind === 1 && dialog.points.length === 2
                ? dialog.points.map(point => toWidget(point)) : []

            function hitTestHandle(local) {
                let best = -1
                let bestDistance = Tokens.cropTouchRadius
                for (let i = 0; i < dialog.corners.length; ++i) {
                    const handle = toWidget(dialog.corners[i])
                    const distance = Math.hypot(handle.x - local.x, handle.y - local.y)
                    if (distance < bestDistance) {
                        bestDistance = distance
                        best = i
                    }
                }
                return best
            }
            function distanceToSegment(start, end, point) {
                const dx = end.x - start.x, dy = end.y - start.y
                const lengthSquared = dx * dx + dy * dy
                const along = lengthSquared > 0
                    ? Math.max(0, Math.min(1, ((point.x - start.x) * dx + (point.y - start.y) * dy) / lengthSquared)) : 0
                return Math.hypot(start.x + along * dx - point.x, start.y + along * dy - point.y)
            }
            // the polygon edge (index of its first point) a press lands on, or -1; the closing edge counts once
            //  the polygon encloses something
            function hitTestEdge(local) {
                const count = dialog.points.length
                const edges = count >= 3 ? count : count - 1
                let best = -1
                let bestDistance = Tokens.cropEdgeTouchRadius
                for (let i = 0; i < edges; ++i) {
                    const distance = distanceToSegment(toWidget(dialog.points[i]), toWidget(dialog.points[(i + 1) % count]), local)
                    if (distance < bestDistance) {
                        bestDistance = distance
                        best = i
                    }
                }
                return best
            }
            // each corner owns one vertical and one horizontal edge and may not cross the opposite ones, so the
            //  crop cannot flip inside out; no aspect ratio is kept, by design (ImageCropWidget::moveCorner)
            function moveCorner(index, to) {
                const clamped = clampToImage(to)
                const minimum = dialog.minCropPx
                let left = dialog.cropRect.x, top = dialog.cropRect.y
                let right = left + dialog.cropRect.width, bottom = top + dialog.cropRect.height
                if (index === 0 || index === 3)
                    left = Math.min(clamped.x, right - minimum)
                else
                    right = Math.max(clamped.x, left + minimum)
                if (index <= 1)
                    top = Math.min(clamped.y, bottom - minimum)
                else
                    bottom = Math.max(clamped.y, top + minimum)
                dialog.cropRect = Qt.rect(left, top, right - left, bottom - top)
            }

            Rectangle {
                x: imageArea.originX
                y: imageArea.originY
                width: dialog.imageWidth * imageArea.imageScale
                height: dialog.imageHeight * imageArea.imageScale
                color: Tokens.cropPaper
            }
            Image {
                x: imageArea.originX
                y: imageArea.originY
                width: dialog.imageWidth * imageArea.imageScale
                height: dialog.imageHeight * imageArea.imageScale
                source: dialog.kind !== 0 ? "image://crop/" + dialog.canvas.cropRevision : ""
                cache: false
                smooth: true
                mipmap: true
            }

            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                // what the shape leaves out: the image with the outline as a hole (all of it while a polygon
                //  encloses nothing yet)
                ShapePath {
                    strokeColor: "transparent"
                    fillColor: Qt.alpha(Tokens.cropBackdrop, Tokens.cropShadeOpacity)
                    fillRule: ShapePath.OddEvenFill
                    // two subpaths, not a PathMultiline: its `paths` reported a binding loop
                    PathPolyline { path: imageArea.imageRectPath }
                    PathPolyline { path: imageArea.closed ? imageArea.outlinePath : [] }
                }
                ShapePath {
                    strokeColor: Tokens.cropOutline
                    strokeWidth: Tokens.cropOutlineWidth
                    fillColor: "transparent"
                    PathPolyline { path: imageArea.closed ? imageArea.outlinePath : imageArea.openPath }
                }
            }

            Repeater {
                model: dialog.corners
                Rectangle {
                    required property var modelData
                    required property int index
                    readonly property point center: imageArea.toWidget(modelData)
                    x: center.x - Tokens.cropHandleRadius
                    y: center.y - Tokens.cropHandleRadius
                    width: 2 * Tokens.cropHandleRadius
                    height: width
                    radius: width / 2
                    color: Qt.alpha(Tokens.cropHandle, index === dialog.dragIndex ? 1 : Tokens.cropHandleRestOpacity)
                    border.width: Tokens.cropHandleBorder
                    border.color: Tokens.cropOutline
                }
            }

            MouseArea {
                anchors.fill: parent
                preventStealing: true
                onPressed: mouse => {
                    const local = Qt.point(mouse.x, mouse.y)
                    let hit = imageArea.hitTestHandle(local)
                    if (hit < 0 && dialog.shapeKind === 1) {
                        // a press on an edge puts a point into it; anywhere else adds the next point - and either
                        //  is then dragged, so a point can be placed precisely by pressing and sliding
                        const position = imageArea.clampToImage(imageArea.toImage(local))
                        const edge = imageArea.hitTestEdge(local)
                        hit = edge >= 0 ? edge + 1 : dialog.points.length
                        const placed = dialog.points.slice()
                        placed.splice(hit, 0, position)
                        dialog.points = placed
                    }
                    dialog.dragIndex = hit
                    dialog.updateOutline()
                }
                onPositionChanged: mouse => {
                    if (dialog.dragIndex < 0)
                        return
                    const position = imageArea.toImage(Qt.point(mouse.x, mouse.y))
                    if (dialog.shapeKind === 1) {
                        const moved = dialog.points.slice()
                        moved[dialog.dragIndex] = imageArea.clampToImage(position)
                        dialog.points = moved
                    } else {
                        imageArea.moveCorner(dialog.dragIndex, position)
                    }
                    dialog.updateOutline()
                }
                onReleased: {
                    dialog.dragIndex = -1
                    dialog.updateOutline()
                }
            }
        }

        // the shape bar: connected floating toolbars - the state as a hint and the two shapes, the corner
        //  radius, and Remove last point (disabled, not hidden, so the bar never changes width)
        Row {
            Layout.alignment: Qt.AlignHCenter
            spacing: Tokens.segmentGap

            ToolbarSegment {
                joinRight: true
                Text {
                    width: Tokens.cropHintWidth
                    height: Tokens.buttonSize
                    leftPadding: Tokens.toolbarSliderPaddingH
                    verticalAlignment: Text.AlignVCenter
                    text: dialog.hint
                    color: Tokens.cropHint
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.labelLargeSize
                    elide: Text.ElideRight
                }
                BarButton {
                    icon: "ic_menu_shape_box"
                    // the ugui crop dialog's labels (screenshot.cpp)
                    tooltip: dialog.canvas.translate("Rectangle")
                    selected: dialog.shapeKind === 0
                    onClicked: dialog.setShapeKind(0)
                }
                BarButton {
                    icon: "ic_crop_polygon"   // a closed polygon crop, not the Polyline tool
                    tooltip: dialog.canvas.translate("Polygon: tap to place points")
                    selected: dialog.shapeKind === 1
                    onClicked: dialog.setShapeKind(1)
                }
            }
            ToolbarSegment {
                joinLeft: true
                joinRight: true
                Item {
                    width: Tokens.buttonSize
                    height: Tokens.buttonSize
                    Icon {
                        anchors.centerIn: parent
                        name: "ic_menu_shape_rounded"
                        color: Tokens.iconOnToolbar
                        size: Tokens.iconSize
                    }
                }
                Item {
                    width: Tokens.cropRadiusSliderWidth
                    height: Tokens.buttonSize
                    ToolbarSlider {
                        id: radiusSlider
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - Tokens.toolbarSliderPaddingH
                        onMoved: {
                            dialog.radius = value * dialog.maxRadius
                            dialog.updateOutline()
                        }
                    }
                    // the radius is kept in pixels, so the slider follows a shape change rather than the radius
                    Binding {
                        target: radiusSlider
                        property: "value"
                        value: Math.min(1, dialog.radius / dialog.maxRadius)
                        when: !radiusSlider.pressed
                        restoreMode: Binding.RestoreNone
                    }
                }
            }
            ToolbarSegment {
                joinLeft: true
                BarButton {
                    icon: "ic_menu_undo"
                    tooltip: qsTr("Remove the last point")
                    enabled: dialog.shapeKind === 1 && dialog.points.length > 0
                    onClicked: dialog.removeLastPoint()
                }
            }
        }

        // what a screenshot includes, as a connected button group (each toggles on its own)
        Row {
            visible: dialog.screenshot
            Layout.alignment: Qt.AlignHCenter
            spacing: Tokens.segmentGap

            Repeater {
                model: [
                    { label: qsTr("Ruling"), bit: 1 },
                    { label: qsTr("PDF / image background"), bit: 2 },
                    { label: qsTr("Annotations"), bit: 4 },
                    { label: qsTr("Keep white"), bit: 8 }
                ].filter(entry => entry.bit !== 8 || dialog.hasBackground)

                CropToggle {
                    required property var modelData
                    required property int index
                    text: modelData.label
                    selected: (dialog.layers & modelData.bit) !== 0
                    first: index === 0
                    last: index === (dialog.hasBackground ? 3 : 2)
                    onClicked: dialog.toggleLayer(modelData.bit)
                }
            }
        }
    }

    // one toggle of the group: inner corners where it meets its neighbours, a full pill while on (Settings'
    //  connected choices), with a check in front of the label while on
    component CropToggle: Item {
        id: toggle
        property string text: ""
        property bool selected: false
        property bool first: false
        property bool last: false
        signal clicked()
        implicitWidth: toggleContent.implicitWidth + 2 * Tokens.choicePaddingH
        implicitHeight: Tokens.choiceHeight
        width: implicitWidth
        height: implicitHeight
        readonly property real outer: height / 2
        readonly property real startCorner: selected || first ? outer : Tokens.choiceInnerCorner
        readonly property real endCorner: selected || last ? outer : Tokens.choiceInnerCorner
        readonly property color contentColor: selected ? Tokens.textOnCropToggleSelected : Tokens.textOnCropToggle

        Rectangle {
            anchors.fill: parent
            topLeftRadius: toggle.startCorner
            bottomLeftRadius: toggle.startCorner
            topRightRadius: toggle.endCorner
            bottomRightRadius: toggle.endCorner
            color: toggle.selected ? Tokens.cropToggleSelected : Tokens.cropToggle
            Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
        }
        Rectangle {
            anchors.fill: parent
            topLeftRadius: toggle.startCorner
            bottomLeftRadius: toggle.startCorner
            topRightRadius: toggle.endCorner
            bottomRightRadius: toggle.endCorner
            color: toggle.contentColor
            opacity: toggleMouse.pressed ? Tokens.pressedStateOpacity : toggleMouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        Row {
            id: toggleContent
            anchors.centerIn: parent
            spacing: Tokens.menuIconLabelGap / 2
            Icon {
                visible: toggle.selected
                anchors.verticalCenter: parent.verticalCenter
                name: "check"
                color: toggle.contentColor
                size: Tokens.tagChipIconSize
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: toggle.text
                color: toggle.contentColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
        }
        MouseArea {
            id: toggleMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: toggle.clicked()
        }
    }
}

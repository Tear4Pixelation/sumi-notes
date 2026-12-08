import QtQuick
import QtQuick.Shapes

// Rounds the canvas pane's corners.  The core draws the canvas as a plain rectangle (a framebuffer blit,
//  which cannot be clipped to a shape), so the window's surface is painted back over each corner: the
//  region between the square corner and its quarter circle.  Lay it over the canvas, the same size.
Item {
    id: corners

    property real radius: 28
    property color color: "black"
    // which corners are rounded (the split view rounds only the ones facing its divider)
    property bool topLeft: true
    property bool topRight: true
    property bool bottomRight: true
    property bool bottomLeft: true

    Repeater {
        model: 4
        Shape {
            required property int index
            visible: [corners.topLeft, corners.topRight, corners.bottomRight, corners.bottomLeft][index]
            // 0 top-left, 1 top-right, 2 bottom-right, 3 bottom-left: each the top-left one rotated
            width: corners.radius
            height: corners.radius
            x: index === 1 || index === 2 ? corners.width - width : 0
            y: index >= 2 ? corners.height - height : 0
            rotation: index * 90
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeWidth: -1
                fillColor: corners.color
                startX: 0; startY: 0
                PathLine { x: corners.radius; y: 0 }
                PathArc { x: 0; y: corners.radius; radiusX: corners.radius; radiusY: corners.radius; direction: PathArc.Counterclockwise }
                PathLine { x: 0; y: 0 }
            }
        }
    }
}

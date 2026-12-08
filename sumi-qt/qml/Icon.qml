import QtQuick
import QtQuick.Window

// An icon from scribbleres/icons in one color (IconProvider recolors its currentColor), at `size` logical
//  pixels, rendered at the screen's pixel ratio.
Image {
    id: icon
    property string name: ""
    property color color: "black"
    property int size: 20

    width: size
    height: size
    visible: name !== ""
    sourceSize: Qt.size(size * Screen.devicePixelRatio, size * Screen.devicePixelRatio)
    // the color goes without its '#', which would start the URL's fragment
    source: name === "" ? "" : "image://icon/" + name + "?" + String(color).substring(1)
}

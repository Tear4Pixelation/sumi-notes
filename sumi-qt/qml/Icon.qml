import QtQuick
import QtQuick.Window
import "Symbols.js" as Symbols

// An icon in one color at `size` logical pixels.  A name Symbols.js maps (tools/symbols.json) is drawn
//  as a Material Symbols Rounded glyph from the app's cut-down icon font; any other name is a
//  scribbleres/icons SVG (IconProvider recolors its currentColor), kept for the Sumi-specific tools that
//  have no good symbol.
Item {
    id: icon
    property string name: ""
    property color color: "black"
    property int size: 20

    readonly property var codepoint: Symbols.codepoints[name]

    width: size
    height: size
    visible: name !== ""

    Text {
        visible: icon.codepoint !== undefined
        anchors.centerIn: parent
        text: icon.codepoint !== undefined ? String.fromCodePoint(icon.codepoint) : ""
        color: icon.color
        font.family: "Material Symbols Rounded"
        font.pixelSize: icon.size
        // the glyph's em box is the icon's square: no line gap around it
        lineHeightMode: Text.FixedHeight
        lineHeight: icon.size
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignHCenter
        renderType: Text.QtRendering
    }
    Image {
        visible: icon.codepoint === undefined
        anchors.fill: parent
        sourceSize: Qt.size(icon.size * Screen.devicePixelRatio, icon.size * Screen.devicePixelRatio)
        // the color goes without its '#', which would start the URL's fragment
        source: icon.codepoint !== undefined || icon.name === "" ? ""
            : "image://icon/" + icon.name + "?" + String(icon.color).substring(1)
    }
}

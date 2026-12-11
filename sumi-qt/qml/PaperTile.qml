import QtQuick
import QtQuick.Window
import QtQuick.Effects
import Sumi

// One paper layout in a chooser (the ugui Add Page tiles, addpagemenu.cpp): its preview, drawn by the core
//  (image://paper/, PaperProvider), and its label below.  kind "tile" shows the whole page and a window onto
//  the ruling at 1:1 (marked "1:1", as the ugui tile is), "page" only the whole page.  `more` makes it the
//  recent row's "More" tile: a frame with a "+" instead of a preview.
Item {
    id: tile

    property string layout: ""
    property string label: ""
    property string kind: "tile"
    property string colors: "doc"           // "doc": the active document's paper; "app": the app config's
    property string revision: ""            // SumiCanvas::paperRevision(), so a theme or zoom change redraws
    property bool selected: false
    property bool more: false
    property real previewWidth: more ? Tokens.paperMoreWidth : Tokens.paperPreviewWidth
    property real previewHeight: Tokens.paperPreviewHeight
    signal clicked()
    signal secondaryClicked()   // right click or long press: the chooser's "edit this layout"

    implicitWidth: previewWidth + 2 * Tokens.paperTilePadding
    implicitHeight: Tokens.paperTilePadding + previewHeight + Tokens.paperLabelGap + labelText.implicitHeight
        + Tokens.paperTilePadding

    readonly property color contentColor: selected ? Tokens.textOnPaperTileSelected : Tokens.paperTileLabel

    Rectangle {
        anchors.fill: parent
        radius: Tokens.paperTileCorner
        color: tile.selected ? Tokens.paperTileSelected : "transparent"
    }
    // flat state layer, as a menu item's
    Rectangle {
        anchors.fill: parent
        radius: Tokens.paperTileCorner
        color: tile.contentColor
        opacity: mouse.pressed ? Tokens.pressedStateOpacity : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
    }

    Image {
        id: preview
        visible: !tile.more
        x: Tokens.paperTilePadding
        y: Tokens.paperTilePadding
        width: tile.previewWidth
        height: tile.previewHeight
        // the core draws at the device px asked for here, so the lines are as crisp as the canvas'
        sourceSize.width: Math.round(width * Screen.devicePixelRatio)
        sourceSize.height: Math.round(height * Screen.devicePixelRatio)
        source: tile.more || tile.layout === "" ? ""
            : "image://paper/" + tile.kind + "/" + tile.colors + "/" + tile.previewWidth + "x" + tile.previewHeight
              + "/" + encodeURIComponent(tile.layout) + "?" + tile.revision
        cache: true
        // rounded like More's frame, concentric with the tile (user)
        layer.enabled: true
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: previewMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }
    }
    Item {
        id: previewMask
        width: tile.previewWidth
        height: tile.previewHeight
        layer.enabled: true
        visible: false
        Rectangle {
            anchors.fill: parent
            radius: Tokens.paperPreviewCorner
            color: "black"
        }
    }
    Text {
        visible: !tile.more && tile.kind === "tile"
        anchors.right: preview.right
        anchors.bottom: preview.bottom
        anchors.rightMargin: Tokens.paperOneToOneInset
        anchors.bottomMargin: Tokens.paperOneToOneInset - 1
        text: "1:1"
        color: Tokens.paperOneToOneLabel
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.paperOneToOneSize
    }

    // "More": a frame around a "+"
    Rectangle {
        visible: tile.more
        x: Tokens.paperTilePadding
        y: Tokens.paperTilePadding
        width: tile.previewWidth
        height: tile.previewHeight
        radius: Tokens.paperPreviewCorner
        color: "transparent"
        border.width: 1
        border.color: Tokens.paperMoreOutline
        Icon {
            anchors.centerIn: parent
            name: "ic_menu_plus"
            size: Tokens.paperMoreIconSize
            color: tile.contentColor
        }
    }

    Text {
        id: labelText
        x: Tokens.paperTilePadding
        y: Tokens.paperTilePadding + tile.previewHeight + Tokens.paperLabelGap
        width: tile.previewWidth
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        text: tile.label
        color: tile.contentColor
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.paperLabelSize
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => mouse.button === Qt.RightButton ? tile.secondaryClicked() : tile.clicked()
        onPressAndHold: mouse => {
            if (mouse.button === Qt.LeftButton) {
                Haptics.tick("long press")
                tile.secondaryClicked()
            }
        }
    }
}

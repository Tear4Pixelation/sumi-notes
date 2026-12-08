import QtQuick
import Sumi

// Where you are in the document, "3 / 12": a quiet chip over the canvas.  The ugui app shows the page number
//  in its status bar instead (a new component here, up for discussion).
Rectangle {
    id: indicator

    required property SumiCanvas canvas

    visible: canvas.pageCount > 0
    implicitHeight: Tokens.chipHeight
    implicitWidth: label.implicitWidth + 2 * Tokens.chipPaddingH
    radius: Tokens.chipCorner
    color: Tokens.chipContainer

    Text {
        id: label
        anchors.centerIn: parent
        text: indicator.canvas.currentPage + " / " + indicator.canvas.pageCount
        color: Tokens.textOnChip
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.labelMediumSize
        font.weight: Tokens.labelLargeWeight
    }
}

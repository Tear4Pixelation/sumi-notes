import QtQuick
import Sumi

// "Fit" in the middle of the pane being zoomed, while letting go now would snap to fit width (ugui's fit toast,
//  ScribbleWidget::showFitToast).  The core decides (SumiCanvas.fitHint, ScribbleArea::nearFitWidth): a pinch,
//  Ctrl+wheel and the zoom button's drag.  It takes no input: it shows while a gesture is going on under it.
Rectangle {
    id: hint

    required property SumiCanvas canvas

    opacity: canvas.fitHint ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }

    implicitWidth: label.implicitWidth + 2 * Tokens.fitHintPaddingH
    implicitHeight: Tokens.fitHintHeight
    radius: height / 2
    color: Tokens.toolbarContainer

    Text {
        id: label
        anchors.centerIn: parent
        text: hint.canvas.translate("Fit")
        color: Tokens.iconOnToolbar
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.fitHintTextSize
        font.weight: Tokens.labelLargeWeight
    }
}

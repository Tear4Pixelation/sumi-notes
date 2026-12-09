import QtQuick
import Sumi

// Settings > Advanced > Input diagnostics: the last pointer events the canvas' window filter saw (SumiCanvas
//  inputLog) - event type, device type / pointer type / name / id, point count, pressure, window and global
//  position, the path taken (pen, touch, Qt) and, for a press, the item paneAt found.  A pane's own line
//  ("pane N press") says what it did with a mouse event Qt delivered to it.  The first line is the frame rate
//  and times (QtFrameStats in sumicanvas.cpp), for pan and zoom on a device.  Takes no input: a plain Rectangle
//  accepts no mouse buttons, so the pen and fingers go through it to the canvas (topmostInputItem).
Rectangle {
    id: readout
    required property SumiCanvas canvas

    visible: canvas.inputDiagnostics
    enabled: false
    width: Math.min(log.implicitWidth, parent.width * Tokens.diagnosticsMaxWidthFraction) + 2 * Tokens.diagnosticsPadding
    height: log.implicitHeight + 2 * Tokens.diagnosticsPadding
    radius: Tokens.diagnosticsCorner
    color: Tokens.diagnosticsContainer

    Text {
        id: log
        x: Tokens.diagnosticsPadding
        y: Tokens.diagnosticsPadding
        width: Math.min(implicitWidth, readout.parent.width * Tokens.diagnosticsMaxWidthFraction)
        // frame rate and times first (SumiCanvas frameStats: once a second while frames are drawn)
        text: (readout.canvas.frameStats.length > 0 ? readout.canvas.frameStats + "\n" : "")
            + (readout.canvas.inputLog.length > 0 ? readout.canvas.inputLog.join("\n")
                : qsTr("Input diagnostics: touch the screen"))
        color: Tokens.textOnDiagnostics
        font.family: Tokens.monoFontFamily
        font.pixelSize: Tokens.diagnosticsTextSize
        wrapMode: Text.WrapAnywhere
    }
}

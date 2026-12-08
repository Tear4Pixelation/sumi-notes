import QtQuick
import Sumi

// M3 snackbar: one line on the inverse surface at the bottom, gone after a few seconds or on a tap.  The
//  Qt UI says here what the core wanted to show that has no Qt version yet (SumiCanvas.notice).
Rectangle {
    id: snackbar

    function show(text) {
        label.text = text
        shown = true
        hideTimer.restart()
    }

    property bool shown: false
    opacity: shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }

    implicitHeight: Tokens.snackbarHeight
    implicitWidth: Math.min(label.implicitWidth + 2 * Tokens.snackbarPaddingH, parent ? parent.width - 2 * Tokens.snackbarMargin : 600)
    radius: Tokens.snackbarCorner
    color: Tokens.snackbarContainer

    Text {
        id: label
        anchors.fill: parent
        anchors.leftMargin: Tokens.snackbarPaddingH
        anchors.rightMargin: Tokens.snackbarPaddingH
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        color: Tokens.textOnSnackbar
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.bodyMediumSize
    }

    Timer {
        id: hideTimer
        interval: Tokens.snackbarDurationMs
        onTriggered: snackbar.shown = false
    }

    MouseArea {
        anchors.fill: parent
        onClicked: snackbar.shown = false
    }
}

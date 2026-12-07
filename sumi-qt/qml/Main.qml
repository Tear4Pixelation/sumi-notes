import QtQuick
import QtQuick.Window
import Sumi

Window {
    id: window
    width: 1100
    height: 820
    visible: true
    title: qsTr("Sumi")
    color: Tokens.canvas

    // fills the window: the core draws the canvas window sized (Application::hostRender)
    SumiCanvas {
        id: canvas
        anchors.fill: parent
    }

    FloatingToolbar {
        canvas: canvas
        visible: canvas.ready
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Tokens.toolbarMargin
    }

    Shortcut {
        sequences: [StandardKey.Undo]
        onActivated: canvas.undo()
    }
    Shortcut {
        sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]  // not StandardKey.Redo: it already holds Ctrl+Shift+Z on Linux, and a key listed twice is ambiguous and fires nothing
        onActivated: canvas.redo()
    }
}

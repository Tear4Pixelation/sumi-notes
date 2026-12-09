import QtQuick
import QtQuick.Templates as T

// Puts a suggested name in the name field of Qt's own FileDialog (the fallback one, shown inside the window
//  with popupType Item): that dialog leaves the field empty for a file that does not exist yet whatever
//  selectedFile / currentFile say (Qt 6.12), where a native dialog shows it.  show(name) is called right
//  after the dialog's open(); it finds the dialog's "fileNameTextField" in the window's overlay and sets its
//  text once the dialog has laid out (and again a little later, in case the dialog clears it while its first
//  folder listing loads).  Does nothing when there is no such field (a native dialog).
Item {
    id: hint

    property string name: ""

    function show(fileName) {
        name = fileName
        apply()
        settleTimer.restart()
    }
    function find(item, objectName) {
        for (const child of item.children) {
            if (child.objectName === objectName)
                return child
            const found = find(child, objectName)
            if (found)
                return found
        }
        return null
    }
    function apply() {
        const overlay = T.Overlay.overlay
        const field = overlay ? find(overlay, "fileNameTextField") : null
        if (field && name !== "" && field.text === "") {
            field.text = name
            // the extension is not part of what is typed over
            const dot = name.lastIndexOf(".")
            field.select(0, dot > 0 ? dot : name.length)
        }
    }

    Timer {
        id: settleTimer
        interval: 60
        repeat: true
        property int ticks: 0
        onRunningChanged: if (running) ticks = 0
        onTriggered: {
            hint.apply()
            if (++ticks >= 5)
                stop()
        }
    }
}

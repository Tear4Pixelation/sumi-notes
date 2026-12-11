import QtQuick
import Sumi

// Undo or Redo: a tap is one step; a drag or a long press opens `panel` (HistoryPanel) for the rest of the
//  press, a right press opens it on Select recent (ugui's History button).  On the floating toolbar beside
//  the tools, on a phone the navigation bar's first segment (docs/agent/qt-spike.md, "Phone layout").
BarButton {
    id: historyButton

    required property HistoryPanel panel

    tracksPress: true
    property point lastScenePos
    onPressStarted: (secondary, scenePos) => {
        lastScenePos = scenePos
        if (secondary)
            panel.begin(scenePos, true)
    }
    onPressMoved: scenePos => {
        lastScenePos = scenePos
        if (pressDragging)
            panel.begin(scenePos, false)
        panel.move(scenePos)
    }
    onPressHeld: panel.begin(lastScenePos, false)
    onPressEnded: panel.end()
}

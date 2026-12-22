import QtQuick
import Sumi

// The caret of every text field (cursorDelegate): 2 wide in primary, error in a field that shows one
//  (Compose: OutlinedTextFieldTokens' caret colors).  A delegate has to blink by itself, as Qt's styles' do.
Rectangle {
    id: caret
    property bool error: false
    readonly property bool shown: parent && parent.activeFocus && !parent.readOnly
        && parent.selectionStart === parent.selectionEnd
    property bool blinkOn: true

    width: 2
    color: error ? Tokens.textCaretError : Tokens.textCaret
    visible: shown && blinkOn

    Connections {
        target: caret.parent
        ignoreUnknownSignals: true
        function onCursorPositionChanged() { caret.blinkOn = true; blink.restart() }
    }
    Timer {
        id: blink
        running: caret.shown && Application.styleHints.cursorFlashTime > 0
        repeat: true
        interval: Application.styleHints.cursorFlashTime / 2
        onTriggered: caret.blinkOn = !caret.blinkOn
    }
}

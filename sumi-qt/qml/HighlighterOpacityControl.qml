import QtQuick
import Sumi

// The highlighter's opacity, a slider and its percent: the global `highlighterOpacity` preference (the same
//  one Settings > Tools edits - highlighter.md), so a change repaints every highlighter stroke at once and
//  both places read the stored value again on prefsChanged.  Steps of 5 between the core's clamp, 10 and 100.
// A drag (user 2026-12-11: "laggy"): a pref write reloads the whole config - every shown document's config
//  and layout, the layer table - and writes the config file, then every prefsChanged binding re-reads.  So
//  while the slider is held, the slider and its label follow the pointer here, the strokes follow through
//  canvas.previewHighlighterOpacity (only the value the core draws with, and a repaint) at most once per
//  Tokens.sliderPreviewIntervalMs, and the preference is written once, on release.
Item {
    id: control

    required property SumiCanvas canvas
    // the label's colour: the toolbar's icon colour on a toolbar, the menu's text in a menu
    property color labelColor: Tokens.iconOnToolbar
    property int sliderWidth: Tokens.highlighterSliderWidth

    property int revision: 0
    readonly property int opacityPercent: {
        // revision: re-read after any pref write (Settings, this slider); a bare read of it would be optimized away
        if (revision < 0 || !canvas.ready)
            return 65
        return canvas.prefValue("highlighterOpacity", "int")
    }
    Connections {
        target: control.canvas
        function onPrefsChanged() { control.revision++ }
    }

    readonly property int sliderPercent: Math.round(slider.value)
    // the newest step of the drag: what the next preview sends and the release writes (kept here because the
    //  Binding below puts the stored value back into the slider as soon as it is let go)
    property int pendingPercent: 0
    function commit() {
        previewTimer.stop()
        if (pendingPercent !== opacityPercent)
            canvas.setPref("highlighterOpacity", "int", pendingPercent)
    }

    implicitWidth: Tokens.highlighterLabelWidth + sliderWidth
    implicitHeight: Tokens.buttonSize

    Text {
        id: percentLabel
        anchors.verticalCenter: parent.verticalCenter
        x: Tokens.toolbarSliderPaddingH
        width: Tokens.highlighterLabelWidth - Tokens.toolbarSliderPaddingH
        text: (slider.pressed ? control.sliderPercent : control.opacityPercent) + "%"
        color: control.labelColor
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.labelLargeSize
    }
    ToolbarSlider {
        id: slider
        anchors.verticalCenter: parent.verticalCenter
        x: Tokens.highlighterLabelWidth
        width: control.sliderWidth - Tokens.toolbarSliderPaddingH
        from: 10
        to: 100
        stepSize: 5
        onMoved: {
            control.pendingPercent = control.sliderPercent
            // a key press moves it without a press: that is a whole change, written at once
            if (!pressed) {
                control.commit()
                return
            }
            if (!previewTimer.running)
                previewTimer.start()
        }
        onPressedChanged: {
            if (pressed)
                control.pendingPercent = control.sliderPercent
            else
                control.commit()
        }
    }
    Timer {
        id: previewTimer
        interval: Tokens.sliderPreviewIntervalMs
        onTriggered: control.canvas.previewHighlighterOpacity(control.pendingPercent)
    }
    // the stored value while no drag is under way
    Binding {
        target: slider
        property: "value"
        value: control.opacityPercent
        when: !slider.pressed
    }
}

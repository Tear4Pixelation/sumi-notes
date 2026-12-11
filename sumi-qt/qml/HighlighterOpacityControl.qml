import QtQuick
import Sumi

// The highlighter's opacity, a slider and its percent: the global `highlighterOpacity` preference (the same
//  one Settings > General edits - highlighter.md), so a change repaints every highlighter stroke at once and
//  both places read the stored value again on prefsChanged.  Steps of 5 between the core's clamp, 10 and 100.
Item {
    id: control

    required property SumiCanvas canvas
    // the label's colour: the toolbar's icon colour on the wide row, the menu's text in the phone menu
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

    implicitWidth: Tokens.highlighterLabelWidth + sliderWidth
    implicitHeight: Tokens.buttonSize

    Text {
        id: percentLabel
        anchors.verticalCenter: parent.verticalCenter
        x: Tokens.toolbarSliderPaddingH
        width: Tokens.highlighterLabelWidth - Tokens.toolbarSliderPaddingH
        text: control.opacityPercent + "%"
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
        onMoved: control.canvas.setPref("highlighterOpacity", "int", Math.round(value))
    }
    // the stored value while no drag is under way
    Binding {
        target: slider
        property: "value"
        value: control.opacityPercent
        when: !slider.pressed
    }
}

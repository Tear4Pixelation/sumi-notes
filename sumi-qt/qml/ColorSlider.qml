import QtQuick
import Sumi

// Hiki's HueSlider (select/ChoicePalette.kt): a 28 track painted with what the slider gives along it, a 4 x
//  36 handle ringed in the menu colour; a press or drag sets the value, Left/Right move it by `keyStep`.
//  `stops` are the track's colours, evenly spaced; `value` is 0..1.
Item {
    id: slider

    property real value: 0
    property var stops: []
    property real keyStep: 0.02
    signal moved(real value)

    implicitHeight: Tokens.colorSliderHandleHeight
    activeFocusOnTab: true

    Rectangle {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: Tokens.colorSliderHeight
        radius: height / 2
        gradient: Gradient {
            id: trackGradient
            orientation: Gradient.Horizontal
        }
        border.width: 1
        border.color: Tokens.colorCellOutline
    }
    // the stops as GradientStop objects, rebuilt when the colours change
    onStopsChanged: {
        const built = []
        for (let i = 0; i < stops.length; ++i)
            built.push(stopComponent.createObject(trackGradient, {
                position: stops.length > 1 ? i / (stops.length - 1) : 0, color: stops[i] }))
        for (const old of trackGradient.stops)
            old.destroy()
        trackGradient.stops = built
    }
    Component { id: stopComponent; GradientStop {} }

    Rectangle {
        x: slider.value * slider.width - width / 2
        anchors.verticalCenter: parent.verticalCenter
        width: Tokens.colorSliderHandleWidth + 2 * Tokens.colorSliderHandleBorder
        height: Tokens.colorSliderHandleHeight + 2 * Tokens.colorSliderHandleBorder
        radius: Tokens.colorSliderHandleCorner + Tokens.colorSliderHandleBorder
        color: Tokens.toolbarContainer
        Rectangle {
            anchors.centerIn: parent
            width: Tokens.colorSliderHandleWidth
            height: Tokens.colorSliderHandleHeight
            radius: Tokens.colorSliderHandleCorner
            color: Tokens.menuActionFilled
        }
    }

    function valueAt(pointX) { return Math.max(0, Math.min(1, pointX / width)) }
    MouseArea {
        anchors.fill: parent
        preventStealing: true
        onPressed: mouse => { slider.forceActiveFocus(); slider.moved(slider.valueAt(mouse.x)) }
        onPositionChanged: mouse => { if (pressed) slider.moved(slider.valueAt(mouse.x)) }
    }
    Keys.onLeftPressed: moved(Math.max(0, value - keyStep))
    Keys.onRightPressed: moved(Math.min(1, value + keyStep))
}

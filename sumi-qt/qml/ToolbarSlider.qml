import QtQuick
import QtQuick.Templates as T
import Sumi

// The slider of a floating toolbar (M3 Expressive: a track split around a narrow handle, which narrows
//  further while pressed), shared by the Paper Patch panel's spacing and the crop dialog's corner radius.
T.Slider {
    id: slider

    height: Tokens.toolbarSliderHandleHeight
    from: 0
    to: 1

    background: Item {
        x: slider.leftPadding
        width: slider.availableWidth
        height: slider.height
        readonly property real handleX: slider.visualPosition * width
        readonly property real handleGap: Tokens.sliderHandleWidth + Tokens.toolbarSliderHandleGap
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, parent.handleX - parent.handleGap / 2)
            height: Tokens.toolbarSliderTrackHeight
            radius: height / 2
            color: Tokens.toolbarSliderActive
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            x: parent.handleX + parent.handleGap / 2
            width: Math.max(0, parent.width - x)
            height: Tokens.toolbarSliderTrackHeight
            radius: height / 2
            color: Tokens.toolbarSliderInactive
        }
    }
    handle: Rectangle {
        x: slider.leftPadding + slider.visualPosition * slider.availableWidth - width / 2
        anchors.verticalCenter: parent.verticalCenter
        width: slider.pressed ? Tokens.sliderHandleWidth / 2 : Tokens.sliderHandleWidth
        height: Tokens.toolbarSliderHandleHeight
        radius: width / 2
        color: Tokens.toolbarSliderActive
    }
}

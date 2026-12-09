import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import Sumi

// Take Photo (the ugui CameraDialog, docs/agent/document-scanning.md "Desktop"): Scan Document's live
//  preview on a desktop with a camera.  The capture is the core's own Camera backend (V4L2 / Media Foundation
//  / AVFoundation, the MJPEG Huffman-table fix included), not Qt Multimedia: the core opens it when a scan
//  starts (canvas.cameraOpen), this polls it on CameraDialog's timer and shows its newest frame
//  (image://scan/camera/<n>).  Capture hands that frame to the scan, Choose File... falls back to the file
//  picker, Cancel or Escape closes the camera.
T.Popup {
    id: dialog

    required property SumiCanvas canvas

    property var cameras: []
    property int current: 0
    property int frameRevision: 0
    property string message: ""

    readonly property bool hasFrame: frameRevision > 0

    readonly property bool wanted: canvas.cameraOpen
    onWantedChanged: wanted ? start() : close()

    function start() {
        refresh()
        frameRevision = 0
        open()
    }
    function refresh() {
        const state = canvas.cameraState()
        if (!state.cameras)
            return
        cameras = state.cameras
        current = state.current
        message = state.message
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    dim: true
    focus: true
    z: 1   // over the scan dialog, whose Add More opens it
    closePolicy: T.Popup.CloseOnEscape
    width: Math.min(parent ? parent.width - 2 * Tokens.scanDialogInset : 0, Tokens.cameraDialogMaxWidth)
    height: Math.min(parent ? parent.height - 2 * Tokens.scanDialogInset : 0, Tokens.cameraDialogMaxHeight)
    padding: Tokens.scanDialogPadding

    onClosed: {
        if (canvas.cameraOpen)
            canvas.cameraCancel()
        frameRevision = 0
    }

    T.Overlay.modal: Rectangle { color: Tokens.scrim }

    // frames arrive on the backend's thread and are taken, not pushed (CameraDialog::pollCamera)
    Timer {
        interval: Tokens.cameraPollMs
        repeat: true
        running: dialog.visible
        onTriggered: {
            if (dialog.canvas.cameraPoll())
                dialog.frameRevision = dialog.canvas.cameraState().frameRevision
            else if (!dialog.hasFrame)
                dialog.refresh()   // "Starting camera..." or the backend's error
        }
    }

    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dialog.visible && dialog.hasFrame
        onActivated: dialog.canvas.cameraCapture()
    }

    background: Rectangle {
        radius: Tokens.dialogCorner
        color: Tokens.dialogContainer
    }

    contentItem: ColumnLayout {
        spacing: Tokens.scanSectionGap

        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: Tokens.menuItemGap
                text: qsTr("Take Photo")
                color: Tokens.dialogTitle
                font.family: Tokens.titleFontFamily
                font.variableAxes: { "wght": Tokens.titleWeight }
                font.pixelSize: Tokens.dialogTitleSize
                elide: Text.ElideRight
            }
            IconButton {
                icon: "ic_menu_cancel"
                contentColor: Tokens.dialogText
                onClicked: dialog.close()
            }
        }

        // the newest frame, or what the camera is doing while there is none
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Tokens.scanImageCorner
            color: Tokens.scanBackdrop
            clip: true
            Image {
                anchors.fill: parent
                fillMode: Image.PreserveAspectFit
                visible: dialog.hasFrame
                source: dialog.hasFrame ? "image://scan/camera/" + dialog.frameRevision : ""
                asynchronous: false
                cache: false
                smooth: true
            }
            Column {
                visible: !dialog.hasFrame
                anchors.centerIn: parent
                spacing: Tokens.menuItemGap
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: "photo_camera"
                    size: Tokens.iconSize
                    color: Tokens.cameraMessage
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: dialog.message
                    color: Tokens.cameraMessage
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.labelLargeSize
                }
            }
        }

        // a laptop with a USB webcam has two, and the built-in one is rarely the one pointed at paper
        Row {
            visible: dialog.cameras.length > 1
            Layout.alignment: Qt.AlignHCenter
            spacing: Tokens.segmentGap
            Repeater {
                model: dialog.cameras.length > 1 ? dialog.cameras : []
                DialogButton {
                    required property string modelData
                    required property int index
                    text: modelData
                    tint: index === dialog.current ? Tokens.dialogAction : Tokens.dialogText
                    onClicked: {
                        dialog.canvas.cameraSelect(index)
                        dialog.frameRevision = 0
                        dialog.refresh()
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            DialogButton {
                text: qsTr("Choose File...")
                onClicked: dialog.canvas.cameraChooseFile()
            }
            Item { Layout.fillWidth: true; height: 1 }
            DialogButton {
                text: qsTr("Capture")
                enabled: dialog.hasFrame
                onClicked: dialog.canvas.cameraCapture()
            }
        }
    }
}

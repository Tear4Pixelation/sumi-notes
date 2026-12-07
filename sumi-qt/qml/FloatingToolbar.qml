import QtQuick
import Sumi

// The canvas toolbar, as Hiki's formatting bar: separate M3 Expressive floating toolbars joined like a split
//  button - the drawing tools and history side by side, and, while open, the quick settings stacked on top
//  of both (the segmentation then runs vertically as well).  Tapping the selected pen or highlighter again
//  opens the quick settings, as it opens the options row in the ugui app; any other tool closes them.
Item {
    id: toolbar
    required property SumiCanvas canvas

    property bool quickSettingsOpen: false
    readonly property bool drawTool: canvas.tool === SumiCanvas.Pen || canvas.tool === SumiCanvas.Highlighter
    readonly property bool quickSettingsShown: quickSettings.visible

    implicitWidth: column.width
    implicitHeight: column.height

    function pickTool(tool) {
        if (canvas.tool === tool && drawTool)
            quickSettingsOpen = !quickSettingsOpen
        else
            canvas.tool = tool
    }

    Connections {
        target: toolbar.canvas
        function onToolChanged() { if (!toolbar.drawTool) toolbar.quickSettingsOpen = false }
    }

    Column {
        id: column
        spacing: Tokens.segmentGap

        ToolbarSegment {
            id: quickSettings
            joinBottom: true
            minimumWidth: bar.width
            opacity: toolbar.quickSettingsOpen ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }

            Repeater {
                model: toolbar.canvas.swatches
                BarButton {
                    required property color modelData
                    swatch: modelData
                    selected: Qt.colorEqual(modelData, toolbar.canvas.penColor)
                    onClicked: toolbar.canvas.penColor = modelData
                }
            }
        }

        Row {
            id: bar
            spacing: Tokens.segmentGap

            ToolbarSegment {
                joinRight: true
                joinTop: toolbar.quickSettingsShown

                BarButton {
                    icon: "ic_menu_draw"
                    selected: toolbar.canvas.tool === SumiCanvas.Pen
                    onClicked: toolbar.pickTool(SumiCanvas.Pen)
                }
                BarButton {
                    icon: "ic_menu_highlight"
                    selected: toolbar.canvas.tool === SumiCanvas.Highlighter
                    onClicked: toolbar.pickTool(SumiCanvas.Highlighter)
                }
                BarButton {
                    icon: "ic_menu_erase"
                    selected: toolbar.canvas.tool === SumiCanvas.Eraser
                    onClicked: toolbar.pickTool(SumiCanvas.Eraser)
                }
                BarButton {
                    icon: "ic_menu_select"
                    selected: toolbar.canvas.tool === SumiCanvas.Select
                    onClicked: toolbar.pickTool(SumiCanvas.Select)
                }
                BarButton {
                    icon: "ic_menu_pan"
                    selected: toolbar.canvas.tool === SumiCanvas.Pan
                    onClicked: toolbar.pickTool(SumiCanvas.Pan)
                }
            }

            ToolbarSegment {
                joinLeft: true
                joinTop: toolbar.quickSettingsShown

                BarButton {
                    icon: "ic_menu_undo"
                    onClicked: toolbar.canvas.undo()
                }
                BarButton {
                    icon: "ic_menu_redo"
                    onClicked: toolbar.canvas.redo()
                }
            }
        }
    }
}

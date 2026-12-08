import QtQuick
import QtQuick.Templates as T
import Sumi

// The Paper Patch panel (ugui's MainWindow::buildRegionPanel, docs/agent/ruling-regions.md): shown while a
//  patch is selected (its "..." button with the select tool), floating beside the patch.  Connected
//  toolbars as the SelectionBar: the kind (Lined, Squared, Dotted, Music, Coordinate System - a segmented
//  choice instead of ugui's dropdown, five buttons fit) and the patch's actions (Background, Outline, Level,
//  Delete), with the line spacing slider stacked under both.  Every control calls the same MainWindow
//  function as the ugui panel, so undo is the same: one step per tap, one per slider drag.
Item {
    id: regionPanel

    required property SumiCanvas canvas

    visible: canvas.regionSelected

    // The side is picked as RegionPanel::calcOffset does: below the patch, else above, else right, else left,
    //  else over the patch at its bottom left (the "..." button and the size handle are at the bottom right).
    //  Always clamped inside the canvas.
    readonly property rect region: canvas.regionRect
    readonly property real margin: Tokens.toolbarMargin
    readonly property real gap: Tokens.regionPanelGap
    readonly property bool fitsBelow: region.y + region.height + gap + height <= canvas.height - margin
    readonly property bool fitsAbove: region.y - gap - height >= margin
    readonly property bool fitsRight: region.x + region.width + gap + width <= canvas.width - margin
    readonly property bool fitsLeft: region.x - gap - width >= margin
    function clampX(value) { return Math.max(margin, Math.min(canvas.width - width - margin, value)) }
    function clampY(value) { return Math.max(margin, Math.min(canvas.height - height - margin, value)) }
    x: clampX(fitsBelow || fitsAbove ? region.x
        : fitsRight ? region.x + region.width + gap
        : fitsLeft ? region.x - gap - width
        : region.x + gap)
    y: clampY(fitsBelow ? region.y + region.height + gap
        : fitsAbove ? region.y - gap - height
        : fitsRight || fitsLeft ? region.y
        : Math.min(region.y + region.height, canvas.height - margin) - gap - height)

    implicitWidth: column.width
    implicitHeight: column.height

    // the kinds in the core's order (SumiHost::RegionKind)
    readonly property var kindIcons: ["density_medium", "grid_4x4", "background_dot_small", "music_note", "line_axis"]

    Column {
        id: column
        spacing: Tokens.segmentGap

        Row {
            id: topRow
            spacing: Tokens.segmentGap

            ToolbarSegment {
                id: kinds
                joinRight: true
                joinBottom: true
                Repeater {
                    model: regionPanel.kindIcons
                    BarButton {
                        required property string modelData
                        required property int index
                        icon: modelData
                        selected: regionPanel.canvas.regionKind === index
                        onClicked: if (!selected) regionPanel.canvas.setRegionKind(index)
                    }
                }
            }

            ToolbarSegment {
                id: actions
                joinLeft: true
                joinBottom: true
                // Background: plain paper over whatever is behind the patch
                BarButton {
                    icon: "format_color_fill"
                    selected: regionPanel.canvas.regionOpaque
                    onClicked: regionPanel.canvas.toggleRegionOpaque()
                }
                BarButton {
                    icon: "border_outer"
                    selected: regionPanel.canvas.regionOutline
                    onClicked: regionPanel.canvas.toggleRegionOutline()
                }
                // Level: the lines horizontal again, the outline kept
                BarButton {
                    icon: "straighten"
                    enabled: regionPanel.canvas.regionAngled
                    onClicked: regionPanel.canvas.levelRegion()
                }
                BarButton {
                    icon: "ic_menu_discard"
                    onClicked: regionPanel.canvas.deleteRegion()
                }
            }
        }

        // the line spacing (a staff's whole band for Music), as wide as the toolbars above
        ToolbarSegment {
            id: spacing
            joinTop: true
            minimumWidth: topRow.width

            Item {
                implicitWidth: topRow.width - 2 * Tokens.toolbarPaddingH
                implicitHeight: Tokens.buttonSize

                Text {
                    id: spacingLabel
                    anchors.verticalCenter: parent.verticalCenter
                    x: Tokens.toolbarSliderPaddingH
                    width: Tokens.regionSpacingLabelWidth
                    text: Math.round(regionPanel.canvas.regionSpacing)
                    color: Tokens.iconOnToolbar
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.labelLargeSize
                }

                T.Slider {
                    id: slider
                    anchors.verticalCenter: parent.verticalCenter
                    x: spacingLabel.x + spacingLabel.width
                    width: parent.width - x - Tokens.toolbarSliderPaddingH
                    height: Tokens.toolbarSliderHandleHeight
                    from: 0
                    to: 1
                    // each step previews (no undo item); letting go records the whole drag as one step
                    onMoved: {
                        regionPanel.canvas.slideRegionSpacing(value)
                        if (!pressed)   // the keyboard: every step is its own drag
                            regionPanel.canvas.endRegionSlide()
                    }
                    onPressedChanged: if (!pressed) regionPanel.canvas.endRegionSlide()

                    background: Item {
                        x: slider.leftPadding
                        width: slider.availableWidth
                        height: slider.height
                        readonly property real handleX: slider.visualPosition * width
                        readonly property real handleGap: Tokens.sliderHandleWidth + 4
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
                // the core's value while no drag is under way (a kind change, undo, another patch)
                Binding {
                    target: slider
                    property: "value"
                    value: regionPanel.canvas.regionSliderPos
                    when: !slider.pressed
                    restoreMode: Binding.RestoreNone
                }
            }
        }
    }
}

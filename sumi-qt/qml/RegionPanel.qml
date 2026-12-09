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
                        tooltip: regionPanel.canvas.regionKindTitle(index)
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
                    // the ugui region panel's words (MainWindow::buildRegionPanel)
                    tooltip: regionPanel.canvas.translate("Cover what is behind the patch with plain paper")
                    selected: regionPanel.canvas.regionOpaque
                    onClicked: regionPanel.canvas.toggleRegionOpaque()
                }
                BarButton {
                    icon: "border_outer"
                    tooltip: regionPanel.canvas.translate("Draw the patch's edge, so it stands out from the page")
                    selected: regionPanel.canvas.regionOutline
                    onClicked: regionPanel.canvas.toggleRegionOutline()
                }
                // Level: the lines horizontal again, the outline kept
                BarButton {
                    icon: "straighten"
                    tooltip: regionPanel.canvas.translate("Make the lines horizontal again")
                    enabled: regionPanel.canvas.regionAngled
                    onClicked: regionPanel.canvas.levelRegion()
                }
                BarButton {
                    icon: "ic_menu_discard"
                    tooltip: regionPanel.canvas.translate("Delete the patch; its writing stays")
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

                ToolbarSlider {
                    id: slider
                    anchors.verticalCenter: parent.verticalCenter
                    x: spacingLabel.x + spacingLabel.width
                    width: parent.width - x - Tokens.toolbarSliderPaddingH
                    // each step previews (no undo item); letting go records the whole drag as one step
                    onMoved: {
                        regionPanel.canvas.slideRegionSpacing(value)
                        if (!pressed)   // the keyboard: every step is its own drag
                            regionPanel.canvas.endRegionSlide()
                    }
                    onPressedChanged: if (!pressed) regionPanel.canvas.endRegionSlide()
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

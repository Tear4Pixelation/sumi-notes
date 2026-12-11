import QtQuick
import QtQuick.Templates as T
import Sumi

// The Paper Patch panel (ugui's MainWindow::buildRegionPanel, docs/agent/ruling-regions.md): shown while a
//  patch is selected (its "..." button with the select tool), floating beside the patch.  Connected
//  toolbars as the SelectionBar: the kind (Lined, Squared, Dotted, Music, Coordinate System - a drop-down as
//  Hiki's block type, a menu of the kinds with the current one marked) and the patch's actions (Background, Outline, Level,
//  Delete), with the line spacing slider stacked under both.  Every control calls the same MainWindow
//  function as the ugui panel, so undo is the same: one step per tap, one per slider drag.
Item {
    id: regionPanel

    required property SumiCanvas canvas
    // false while the active pane is a document window's (whose region positions are its own)
    property bool paneHere: true

    visible: canvas.regionSelected && paneHere

    // Uneven lines: RegionLineMarks.qml shows its strip on the patch's edge while this is on.  On whenever
    //  the patch has marks (selecting an uneven patch shows its controls), or after the toggle is turned on
    //  and before the first mark is placed.  Turning it off makes the patch even again and keeps its marks
    //  with it (canvas.setRegionUneven, one undo step); turning it on brings them back (one step).
    property bool markingRequested: false
    readonly property bool uneven: canvas.regionMarks.length > 0
    readonly property bool marking: uneven || markingRequested
    onVisibleChanged: if (!visible) markingRequested = false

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
    readonly property var kindNames: [qsTr("Lined"), qsTr("Squared"), qsTr("Dotted"), qsTr("Music"), qsTr("Coordinate System")]

    MenuPopup {
        id: kindMenu
        canvas: regionPanel.canvas
    }

    // the drop-down button: a pill of the bar's height, icon + label + chevron, in the selected colors while
    //  its menu is open
    component KindButton: Item {
        id: kindButton
        property int kindIndex: 0
        property bool open: false
        signal clicked()
        readonly property color contentColor: open ? Tokens.iconOnSelected : Tokens.iconOnToolbar

        implicitWidth: Tokens.regionKindButtonPaddingH * 2 + Tokens.iconSize + Tokens.regionKindGap
            + Math.max(Tokens.regionKindLabelMinWidth, label.implicitWidth) + Tokens.regionKindGap + Tokens.iconSize
        implicitHeight: Tokens.buttonSize

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: kindButton.open ? Tokens.selectedContainer : "transparent"
            Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
        }
        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: kindButton.contentColor
            opacity: mouse.pressed ? Tokens.pressedStateOpacity : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
            Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
        }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            x: Tokens.regionKindButtonPaddingH
            spacing: Tokens.regionKindGap
            Icon {
                name: regionPanel.kindIcons[kindButton.kindIndex]
                color: kindButton.contentColor
                size: Tokens.iconSize
            }
            Text {
                id: label
                width: Math.max(Tokens.regionKindLabelMinWidth, implicitWidth)
                anchors.verticalCenter: parent.verticalCenter
                text: regionPanel.kindNames[kindButton.kindIndex]
                color: kindButton.contentColor
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
            Icon {
                name: "chevron_down"
                color: kindButton.contentColor
                size: Tokens.iconSize
                rotation: kindButton.open ? 180 : 0
                Behavior on rotation { SpringAnimation { spring: Tokens.spatialSpring; damping: Tokens.spatialDamping } }
            }
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: kindButton.clicked()
        }
    }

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
                // the kind as a drop-down (Hiki's BlockKindButton): the current kind's icon, label and a
                //  chevron that turns while the menu is open; the menu lists every kind, current one marked
                KindButton {
                    id: kindButton
                    kindIndex: regionPanel.canvas.regionKind
                    open: kindMenu.visible
                    onClicked: {
                        kindMenu.groups = [regionPanel.kindNames.map((name, index) => ({
                            text: name,
                            icon: regionPanel.kindIcons[index],
                            checked: index === regionPanel.canvas.regionKind,
                            onTriggered: () => {
                                if (index !== regionPanel.canvas.regionKind)
                                    regionPanel.canvas.setRegionKind(index)
                            }
                        }))]
                        kindMenu.openBelow(kindButton)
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
                // Uneven: one dot per printed line along the patch's edge, for a scan whose lines are not
                //  evenly spaced.  Off: even lines with the usual controls, the marks kept for turning it on
                //  again
                BarButton {
                    icon: "format_line_spacing"
                    tooltip: regionPanel.marking
                        ? regionPanel.canvas.translate("Evenly spaced lines again; the marks are kept for later")
                        : regionPanel.canvas.regionKeptMarks
                        ? regionPanel.canvas.translate("Uneven lines again, as marked before")
                        : regionPanel.canvas.translate("Mark the lines of the page behind, one dot per line")
                    selected: regionPanel.marking
                    onClicked: {
                        const turnOn = !regionPanel.marking
                        regionPanel.markingRequested = turnOn
                        // no undo step when there are no marks to keep, or none kept to bring back
                        regionPanel.canvas.setRegionUneven(turnOn)
                    }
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
            joinBottom: regionPanel.marking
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

        // while marking: Detect Lines, Clear, and how the strip works
        ToolbarSegment {
            id: markRow
            visible: regionPanel.marking
            joinTop: true
            minimumWidth: topRow.width

            BarButton {
                icon: "auto_fix"
                tooltip: regionPanel.canvas.translate("Detect the lines of the page behind the patch")
                onClicked: regionPanel.canvas.detectRegionLines()
            }
            BarButton {
                icon: "ink_eraser"
                tooltip: regionPanel.canvas.translate("Remove every mark: evenly spaced lines again")
                enabled: regionPanel.canvas.regionMarks.length > 0
                onClicked: regionPanel.canvas.setRegionMarks([])
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: topRow.width - 2 * Tokens.buttonSize - 2 * Tokens.toolbarPaddingH - Tokens.toolbarSliderPaddingH
                leftPadding: Tokens.toolbarSliderPaddingH
                text: regionPanel.canvas.translate("Tap the edge strip to add a line, drag a dot to move it, tap it to remove it")
                wrapMode: Text.WordWrap
                color: Tokens.iconOnToolbar
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelMediumSize
            }
        }
    }
}

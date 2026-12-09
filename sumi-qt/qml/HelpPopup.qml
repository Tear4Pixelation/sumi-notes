import QtQuick
import QtQuick.Templates as T
import Sumi

// The options rows' Help (ugui: createHelpButton, the "?" at the end of each options row): a list of the
//  row's items, each with the Qt row's own icon, its name and what it does, opened by the row's Help button
//  under the row.  ugui's popup was an ArrowPopup; here it is an M3 rich tooltip card (RichTooltip's
//  colours, corners, padding and type), persistent until a tap anywhere or Escape, as ugui's.
// entries: [{ icon | swatch | lineWidth, title, desc }] - title and desc in English, translated through the
//  core (canvas.translate), so the ugui app's translations apply where its words are kept.
T.Popup {
    id: help

    required property SumiCanvas canvas
    property var entries: []

    function openUnder(toolbar, button) {
        anchorX = button.mapToItem(parent, button.width, 0).x
        anchorY = toolbar.mapToItem(parent, 0, toolbar.height).y + Tokens.toolbarMenuGap
        open()
    }
    // the Help button's tap: the press on it already closed an open popup (press outside), so a tap right
    //  after a close is that close and does not open it again
    function toggleUnder(toolbar, button) {
        if (visible)
            close()
        else if (Date.now() - closedAt > Tokens.helpReopenGuardMs)
            openUnder(toolbar, button)
    }
    property real anchorX: 0
    property real anchorY: 0
    property double closedAt: 0
    onClosed: closedAt = Date.now()

    parent: T.Overlay.overlay
    padding: 0
    modal: false
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    // from the card's implicit size: the popup sizes its contentItem to its own size, so binding to the
    //  card's width / height would loop
    implicitWidth: card.implicitWidth
    implicitHeight: card.implicitHeight
    // its right edge at the Help button's (the button ends the row), clamped into the window
    x: Math.max(Tokens.tooltipWindowMargin, Math.min(anchorX - implicitWidth,
        (parent ? parent.width : 0) - implicitWidth - Tokens.tooltipWindowMargin))
    y: Math.max(Tokens.tooltipWindowMargin, Math.min(anchorY, (parent ? parent.height : 0) - implicitHeight - Tokens.tooltipWindowMargin))

    background: Item {
        Rectangle {
            anchors.fill: parent
            anchors.topMargin: Tokens.menuShadowOffsetY
            anchors.bottomMargin: -Tokens.menuShadowOffsetY
            radius: Tokens.richTooltipCorner
            color: Tokens.shadow
        }
    }

    contentItem: Rectangle {
        id: card
        implicitWidth: Tokens.richTooltipMaxWidth
        implicitHeight: rows.implicitHeight + 2 * Tokens.helpPaddingV
        radius: Tokens.richTooltipCorner
        color: Tokens.richTooltipContainer

        TapHandler { onTapped: help.close() }

        Column {
            id: rows
            x: Tokens.richTooltipPaddingH
            y: Tokens.helpPaddingV
            width: card.implicitWidth - 2 * Tokens.richTooltipPaddingH
            spacing: Tokens.helpRowGap

            Repeater {
                model: help.entries
                Row {
                    id: entryRow
                    required property var modelData
                    width: rows.width
                    spacing: Tokens.helpIconGap

                    // the row's own picture of the item: its icon, a swatch dot, or a preset's bar
                    Item {
                        width: Tokens.iconSize
                        height: Tokens.iconSize
                        Icon {
                            visible: !!entryRow.modelData.icon
                            anchors.centerIn: parent
                            name: entryRow.modelData.icon || ""
                            size: Tokens.iconSize
                            color: Tokens.richTooltipSubhead
                        }
                        Rectangle {
                            visible: !!entryRow.modelData.swatch
                            anchors.centerIn: parent
                            width: Tokens.swatchSize
                            height: Tokens.swatchSize
                            radius: width / 2
                            color: entryRow.modelData.swatch || "transparent"
                            border.width: 1
                            border.color: Tokens.swatchOutline
                        }
                        Rectangle {
                            visible: !!entryRow.modelData.lineWidth
                            anchors.centerIn: parent
                            width: Tokens.iconSize
                            height: entryRow.modelData.lineWidth || 0
                            radius: height / 2
                            color: Tokens.richTooltipSubhead
                        }
                    }
                    Column {
                        width: entryRow.width - Tokens.iconSize - Tokens.helpIconGap
                        Text {
                            width: parent.width
                            text: help.canvas.translate(entryRow.modelData.title)
                            color: Tokens.richTooltipSubhead
                            font.family: Tokens.fontFamily
                            font.pixelSize: Tokens.titleSmallSize
                            font.weight: Font.Medium
                            wrapMode: Text.Wrap
                        }
                        Text {
                            width: parent.width
                            text: help.canvas.translate(entryRow.modelData.desc)
                            color: Tokens.richTooltipText
                            font.family: Tokens.fontFamily
                            font.pixelSize: Tokens.bodyMediumSize
                            lineHeight: Tokens.bodyMediumLineHeight
                            lineHeightMode: Text.FixedHeight
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }
    }
}

import QtQuick
import QtQuick.Controls
import Sumi

// M3 rich tooltip (androidx Compose material3 RichTooltip, RichTooltipTokens): an optional subhead
//  (titleSmall), supporting text (bodyMedium), optional action, on surfaceContainer with 12 px corners at
//  elevation level 2, at most 320 wide.  The Qt UI's help tips: ugui's one-time arrow popups (the History
//  tip on the History button) and the options rows' Help popup (HelpPopup).
// Persistent, as ugui's tips are: it stays until its owner hides it, or a tap on it (or its action).  It
//  lives in the window's overlay, above the canvas but under every popup (a menu or the Help opened while
//  it shows covers it) and the plain tooltip, and is placed
//  under `anchorItem` (above it in the window's bottom half), centred on it and clamped into the window.
Item {
    id: tip

    property Item anchorItem: null
    property string subhead: ""
    property string text: ""
    property string actionText: ""
    property bool shown: false
    property bool suppressed: false   // out of the way for now (something it would sit behind is open), still due
    // extra height to clear below the anchor (the quick settings stacked under the toolbar)
    property real anchorExtraHeight: 0
    // a change that moves the anchor (the toolbar re-centring, a row opening): bind it here to re-place
    property var placementKey
    default property alias content: extra.data   // more content under the text (HelpPopup's rows)
    signal dismissed()
    signal actionClicked()

    parent: Overlay.overlay
    z: Tokens.richTooltipZ
    width: card.width
    height: card.height
    opacity: shown && !suppressed && anchorItem !== null && anchorItem.visible ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }

    onShownChanged: place()
    onPlacementKeyChanged: place()
    onAnchorExtraHeightChanged: place()
    onHeightChanged: place()
    function place() {
        if (!anchorItem || !parent)
            return
        const anchor = anchorItem.mapToItem(parent, 0, 0)
        const below = anchor.y + anchorItem.height / 2 < parent.height / 2
        const left = anchor.x + (anchorItem.width - width) / 2
        x = Math.max(Tokens.tooltipWindowMargin, Math.min(left, parent.width - width - Tokens.tooltipWindowMargin))
        y = below ? anchor.y + anchorItem.height + anchorExtraHeight + Tokens.tooltipAnchorGap
                  : anchor.y - height - Tokens.tooltipAnchorGap
    }

    // elevation level 2, as the menus
    Rectangle {
        anchors.fill: card
        anchors.topMargin: Tokens.menuShadowOffsetY
        anchors.bottomMargin: -Tokens.menuShadowOffsetY
        radius: Tokens.richTooltipCorner
        color: Tokens.shadow
    }

    Rectangle {
        id: card
        width: Math.min(Tokens.richTooltipMaxWidth, Math.max(Tokens.tooltipMinWidth,
            Math.max(subheadLabel.implicitWidth, bodyLabel.implicitWidth, extra.childrenRect.width) + 2 * Tokens.richTooltipPaddingH))
        height: column.height
        radius: Tokens.richTooltipCorner
        color: Tokens.richTooltipContainer

        MouseArea {
            anchors.fill: parent
            onClicked: tip.dismissed()
        }

        Column {
            id: column
            x: Tokens.richTooltipPaddingH
            width: card.width - 2 * Tokens.richTooltipPaddingH

            // the subhead's baseline HeightToSubheadFirstLine from the top
            Item {
                visible: tip.subhead !== ""
                width: parent.width
                height: Tokens.richTooltipSubheadTop
                Text {
                    id: subheadLabel
                    text: tip.subhead
                    width: parent.width
                    y: parent.height - baselineOffset
                    color: Tokens.richTooltipSubhead
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.titleSmallSize
                    font.weight: Font.Medium
                    wrapMode: Text.Wrap
                }
            }
            // the text's first baseline HeightFromSubheadToTextFirstLine under the subhead's (or the
            //  subhead's distance from the top without one), TextBottomPadding under its last line
            Item {
                visible: tip.text !== ""
                width: parent.width
                height: bodyLabel.y + bodyLabel.height + (tip.actionText !== "" ? 0 : Tokens.richTooltipTextBottom)
                Text {
                    id: bodyLabel
                    text: tip.text
                    width: Math.min(implicitWidth, parent.width)
                    y: (tip.subhead !== "" ? Tokens.richTooltipTextTop : Tokens.richTooltipSubheadTop) - baselineOffset
                    color: Tokens.richTooltipText
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.bodyMediumSize
                    lineHeight: Tokens.bodyMediumLineHeight
                    lineHeightMode: Text.FixedHeight
                    wrapMode: Text.Wrap
                }
            }
            Column {
                id: extra
                width: parent.width
            }
            Item {
                visible: tip.actionText !== ""
                width: parent.width
                height: Tokens.richTooltipActionHeight + Tokens.richTooltipActionBottom
                Text {
                    text: tip.actionText
                    height: Tokens.richTooltipActionHeight
                    verticalAlignment: Text.AlignVCenter
                    color: Tokens.richTooltipAction
                    font.family: Tokens.fontFamily
                    font.pixelSize: Tokens.labelLargeSize
                    font.weight: Tokens.labelLargeWeight
                    MouseArea {
                        anchors.fill: parent
                        onClicked: tip.actionClicked()
                    }
                }
            }
        }
    }
}

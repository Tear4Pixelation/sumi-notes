import QtQuick
import Sumi

// One group of a MenuPanel: its own surface (MenuSurface, outer corners where it starts or ends the menu,
//  inner where it meets another segment), menuGroupPadding inside, the content stacked menuItemGap apart.
//  `label` puts a caption first (Hiki's labelMedium caption over a panel, "Colour of ...").
Item {
    id: segment

    property bool first: false
    property bool last: false
    property string label: ""
    default property alias content: column.data

    width: Tokens.penMenuWidth
    implicitHeight: column.implicitHeight + 2 * Tokens.menuGroupPadding
    height: implicitHeight

    MenuSurface {
        anchors.fill: parent
        first: segment.first
        last: segment.last
    }

    Column {
        id: column
        x: Tokens.menuGroupPadding
        y: Tokens.menuGroupPadding
        width: segment.width - 2 * Tokens.menuGroupPadding
        spacing: Tokens.menuItemGap

        Text {
            visible: segment.label !== ""
            width: parent.width
            topPadding: Tokens.menuLabelPaddingTop
            bottomPadding: Tokens.menuLabelPaddingBottom
            leftPadding: Tokens.menuItemPaddingH
            rightPadding: Tokens.menuItemPaddingH
            elide: Text.ElideRight
            text: segment.label
            color: Tokens.menuText
            opacity: Tokens.menuCaptionOpacity
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelMediumSize
            font.weight: Tokens.labelLargeWeight
        }
    }
}

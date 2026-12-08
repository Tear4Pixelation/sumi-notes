import QtQuick
import QtQuick.Effects
import Sumi

// One group of a menu: its own surface (elevation 2), 4 padding on every side, items 2 apart.  The groups of
//  a menu are connected surfaces 2 apart: outer corners 16 at the menu's top and bottom, 8 where two meet.
Item {
    id: group

    required property var entries
    required property SumiCanvas canvas
    required property MenuPopup menu
    property bool first: false
    property bool last: false
    property bool inSubmenu: false

    readonly property bool hasIcons: entries.some(entry => !!entry.icon)
    // the widest item: the menu makes every group as wide as its widest (MenuPopup)
    readonly property real contentWidth: {
        let widest = 0
        for (let i = 0; i < column.children.length; ++i)
            widest = Math.max(widest, column.children[i].implicitWidth || 0)
        return widest + 2 * Tokens.menuGroupPadding
    }

    implicitHeight: column.implicitHeight + 2 * Tokens.menuGroupPadding

    Rectangle {
        anchors.fill: parent
        color: Tokens.toolbarContainer
        topLeftRadius: group.first ? Tokens.menuOuterCorner : Tokens.menuInnerCorner
        topRightRadius: topLeftRadius
        bottomLeftRadius: group.last ? Tokens.menuOuterCorner : Tokens.menuInnerCorner
        bottomRightRadius: bottomLeftRadius
        layer.enabled: true
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Tokens.shadow
            shadowHorizontalOffset: 0
            shadowVerticalOffset: Tokens.menuShadowOffsetY
            shadowBlur: 1.0
            blurMax: Tokens.menuShadowBlur
        }
    }

    Column {
        id: column
        x: Tokens.menuGroupPadding
        y: Tokens.menuGroupPadding
        width: group.width - 2 * Tokens.menuGroupPadding
        spacing: Tokens.menuItemGap

        Repeater {
            model: group.entries
            MenuItemDelegate {
                required property var modelData
                required property int index
                width: column.width
                entry: modelData
                canvas: group.canvas
                menu: group.menu
                leadingSlot: group.hasIcons
                inSubmenu: group.inSubmenu
                menuTop: group.first && index === 0
                menuBottom: group.last && index === group.entries.length - 1
            }
        }
    }
}

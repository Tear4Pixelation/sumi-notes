import QtQuick
import QtQuick.Effects
import Sumi

// A menu group's surface (elevation 2): outer corners 16 at the top of the first group and the bottom of the
//  last, 8 where two groups meet.  Shared by MenuGroup, a menu's leading content (the Add Page paper chooser)
//  and popups built like a menu (Create Notebook's Cover and Pages pickers).
Rectangle {
    property bool first: true
    property bool last: true

    color: Tokens.toolbarContainer
    topLeftRadius: first ? Tokens.menuOuterCorner : Tokens.menuInnerCorner
    topRightRadius: topLeftRadius
    bottomLeftRadius: last ? Tokens.menuOuterCorner : Tokens.menuInnerCorner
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

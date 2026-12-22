import QtQuick
import Sumi

// One menu item (Hiki's HikiMenu item, M3 Expressive vertical menu): 48 high, 12 padding, an optional 20
//  leading icon 8 from the label, trailing text or a submenu arrow 8 after it.  Corners 4, at the menu's top
//  and bottom concentric with the group (12); hovered, pressed and selected 12.  Flat state layer.
// `entry` is a plain object (EditorMenus.qml): action (a core action name: title, enabled and checked come
//  from the core), or text + onTriggered; icon, trailing (default: the action's shortcut), danger,
//  checked (a value or a function, for a host-side toggle), submenu (groups, like a menu's).
Item {
    id: item

    required property var entry
    required property SumiCanvas canvas
    required property MenuPopup menu
    property bool leadingSlot: false   // the group has icons: every label starts at the same x
    property bool menuTop: false       // the first item of the menu, and the last
    property bool menuBottom: false
    property bool inSubmenu: false

    readonly property string action: entry.action || ""
    CoreAction { id: command; canvas: item.canvas; name: item.action }
    readonly property string text: entry.text || command.title
    // trailing text: the entry's own, else the action's keyboard shortcut (Hiki's menus show them)
    readonly property string trailingText: entry.trailing !== undefined ? entry.trailing : command.shortcut
    readonly property bool hasSubmenu: !!entry.submenu
    readonly property bool active: hasSubmenu && !inSubmenu && menu.openSubmenuKey === menu.entryKey(entry)
    readonly property bool danger: !!entry.danger
    readonly property bool selected: !danger && (entry.checked !== undefined
        ? (typeof entry.checked === "function" ? entry.checked() : entry.checked)
        : (action !== "" && command.checked))
    enabled: entry.enabled !== undefined ? entry.enabled : (action === "" || command.enabled)

    readonly property color disabledColor: Tokens.vibrant ? Tokens.menuText : Tokens.disabledContent
    readonly property color contentColor: selected ? Tokens.iconOnSelected
        : !enabled ? disabledColor : danger ? Tokens.menuDanger : Tokens.menuText
    readonly property color iconColor: selected ? Tokens.iconOnSelected
        : !enabled ? disabledColor : danger ? Tokens.menuDanger : Tokens.menuIcon

    implicitHeight: Tokens.menuItemHeight
    // not from trailing.visible: that is false while the menu is closed, which is when MenuPopup measures it
    readonly property bool showsTrailing: trailingText !== "" && !hasSubmenu
    implicitWidth: Tokens.menuItemPaddingH * 2 + (leadingSlot ? Tokens.menuIconSize + Tokens.menuIconLabelGap : 0)
        + label.implicitWidth + (showsTrailing ? Tokens.menuTrailingGap + trailing.implicitWidth : 0)
        + (hasSubmenu ? Tokens.menuTrailingGap + arrow.width : 0)

    readonly property bool lit: mouse.containsMouse || mouse.pressed || active || selected
    readonly property real topCorner: lit ? Tokens.menuItemActiveCorner : menuTop ? Tokens.menuItemEndCorner : Tokens.menuItemInnerCorner
    readonly property real bottomCorner: lit ? Tokens.menuItemActiveCorner : menuBottom ? Tokens.menuItemEndCorner : Tokens.menuItemInnerCorner

    Rectangle {
        anchors.fill: parent
        topLeftRadius: item.topCorner
        topRightRadius: item.topCorner
        bottomLeftRadius: item.bottomCorner
        bottomRightRadius: item.bottomCorner
        color: item.selected ? Tokens.selectedContainer : "transparent"
        opacity: item.enabled ? 1 : Tokens.disabledContentOpacity
    }

    // state layer
    Rectangle {
        anchors.fill: parent
        topLeftRadius: item.topCorner
        topRightRadius: item.topCorner
        bottomLeftRadius: item.bottomCorner
        bottomRightRadius: item.bottomCorner
        color: item.contentColor
        opacity: !item.enabled ? 0 : mouse.pressed || item.active ? Tokens.pressedStateOpacity
            : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
        Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
    }

    Row {
        id: content
        anchors.left: parent.left
        anchors.leftMargin: Tokens.menuItemPaddingH
        anchors.verticalCenter: parent.verticalCenter
        spacing: Tokens.menuIconLabelGap
        opacity: item.enabled ? 1 : Tokens.disabledContentOpacity

        Item {
            visible: item.leadingSlot
            width: Tokens.menuIconSize
            height: Tokens.menuIconSize
            Icon {
                anchors.centerIn: parent
                name: item.entry.icon || ""
                color: item.iconColor
                size: Tokens.menuIconSize
            }
        }

        Text {
            id: label
            text: item.text
            color: item.contentColor
            font.family: Tokens.fontFamily
            font.pixelSize: Tokens.labelLargeSize
            font.weight: Tokens.labelLargeWeight
        }
    }

    Text {
        id: trailing
        visible: item.showsTrailing
        anchors.right: parent.right
        anchors.rightMargin: Tokens.menuItemPaddingH
        anchors.verticalCenter: parent.verticalCenter
        text: item.trailingText
        color: item.selected ? Tokens.iconOnSelected : item.enabled ? Tokens.menuIcon : item.disabledColor
        opacity: content.opacity
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.labelLargeSize
    }

    Icon {
        id: arrow
        visible: item.hasSubmenu
        anchors.right: parent.right
        anchors.rightMargin: Tokens.menuItemPaddingH
        anchors.verticalCenter: parent.verticalCenter
        name: "chevron_right"
        color: item.iconColor
        size: Tokens.menuIconSize
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: item.enabled
        // hovering an item of the main column opens its submenu, or closes the one that is open
        onContainsMouseChanged: {
            if (!containsMouse || item.inSubmenu)
                return
            if (item.hasSubmenu)
                item.menu.openSubmenu(item.entry, item, true)
            else
                item.menu.closeSubmenu()
        }
        onClicked: {
            if (item.hasSubmenu)
                item.menu.openSubmenu(item.entry, item, false)
            else
                item.menu.activate(item.entry)
        }
    }
}

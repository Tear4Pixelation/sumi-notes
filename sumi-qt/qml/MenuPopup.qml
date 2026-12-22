import QtQuick
import QtQuick.Templates as T
import Sumi

// A menu (Hiki's HikiMenu, M3 Expressive vertical menu): groups of items as connected surfaces, each as
//  wide as the widest item (112 to 280).  Opened below a button (openBelow), its left edge on the button's,
//  or its right edge when alignRight.  An item with a submenu opens it beside the item, its first item level
//  with it, to the left of a right-aligned menu, else to the right; hovering another item closes it.  The
//  submenu is drawn inside this popup rather than as a popup of its own, so a press on it is never an
//  outside press that closes the menu under it.
// groups: an array of arrays of entries (MenuItemDelegate).  An entry whose action the core does not have
//  (another platform's, a debug one) is left out, and a group left empty with it.
T.Popup {
    id: menu

    required property SumiCanvas canvas
    property var groups: []
    // narrowest the menu gets: M3's 112, more for a drop-down (a settings menu field), which looks lost
    //  when it is much narrower than the field it opens from
    property int minWidth: Tokens.menuMinWidth
    // something other than items as the menu's first group, on a group surface of its own and as wide as it
    //  needs (the menu's width cap does not apply to it): the Add Page menu's paper chooser.  Its item is
    //  `leadingItem`; a reload() it has runs each time the menu opens.  groupsHidden hides the item groups
    //  while the content wants the room (the chooser's full grid).
    property Component leadingContent: null
    property Item leadingItem: null
    property bool groupsHidden: false
    // room below the menu's top for the leading content, inside the window's margin
    readonly property real leadingMaxHeight: parent ? parent.height - y - Tokens.menuOffset
        - 2 * Tokens.menuGroupPadding : 0
    // ... and across: the window less the margins on both sides (a phone)
    readonly property real leadingMaxWidth: parent ? parent.width - 2 * Tokens.menuOffset
        - 2 * Tokens.menuGroupPadding : 0

    property var openSubmenuEntry: null
    // which item's submenu is open, by key: an entry reaches a delegate as a copy (a Repeater's modelData),
    //  so it cannot be compared by identity
    readonly property string openSubmenuKey: openSubmenuEntry ? entryKey(openSubmenuEntry) : ""
    function entryKey(entry) { return entry.action || entry.text || "" }
    property real submenuY: 0
    property bool submenuOnLeft: false

    parent: T.Overlay.overlay
    padding: 0
    margins: Tokens.menuOffset
    // modal without a dim: the press that closes the menu is used up, as ugui's (it never starts a stroke,
    //  and a press on the button that opened it closes it rather than opening it again)
    modal: true
    dim: false
    // Escape as a window shortcut: the popup does not reliably get the key focus CloseOnEscape needs
    Shortcut {
        sequence: "Escape"
        enabled: menu.visible
        onActivated: menu.close()
    }
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    background: null
    // a template Popup has no implicit size of its own (a style gives it one), and a modal popup whose item
    //  is 0 x 0 swallows the mouse wheel over its content (the wheel is delivered to a modal popup only where
    //  the popup item contains the point): scrolling the Add Page grid did nothing
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    onClosed: closeSubmenu()

    // filtered when the menu opens (and a submenu when it opens): which actions exist does not change while
    //  a menu is up
    property var shownGroups: []
    property var shownSubmenuGroups: []
    onAboutToShow: {
        shownGroups = visibleGroups(groups)
        if (leadingItem && leadingItem.reload)
            leadingItem.reload()
    }
    function visibleGroups(source) {
        const shown = []
        for (const group of source || []) {
            const entries = group.filter(entry => entry.visible !== false
                && (!entry.action || canvas.exists(entry.action)))
            if (entries.length > 0)
                shown.push(entries)
        }
        return shown
    }

    property real anchorX: 0  // the opening button's left or right edge, in the overlay
    function openBelow(button, alignRight, gap) {
        const corner = button.mapToItem(parent, alignRight ? button.width : 0, button.height)
        anchorX = corner.x
        const menuGap = gap === undefined ? Tokens.menuOffset : gap
        const below = corner.y + menuGap
        // a menu that does not fit below its button opens above it when it fits there (a dropdown never covers
        //  its own button); one that fits neither way moves until it fits (Page Setup's 13 rulings) - a Popup
        //  squeezed by its margins never moves itself.  Not with leading content, which sizes itself to the room
        //  below
        if (leadingContent === null) {
            shownGroups = visibleGroups(groups)
            mainColumn.forceLayout()
            const menuHeight = mainColumn.height
            const buttonTop = corner.y - button.height
            const above = buttonTop - menuGap - menuHeight
            if (below + menuHeight > parent.height - Tokens.menuOffset && above >= Tokens.menuOffset)
                y = above
            else
                y = Math.max(Tokens.menuOffset, Math.min(below, parent.height - menuHeight - Tokens.menuOffset))
        } else
            y = below
        menuAlignRight = !!alignRight
        open()
    }
    property bool menuAlignRight: false
    // at a point (a right click): its top-left corner there, flipped up or left when it does not fit
    function openAt(item, pointX, pointY) {
        const point = item.mapToItem(parent, pointX, pointY)
        shownGroups = visibleGroups(groups)  // laid out before it opens, for the flips below
        mainColumn.forceLayout()
        menuAlignRight = point.x + mainColumn.width > parent.width - Tokens.menuOffset
        anchorX = point.x
        const height = mainColumn.height
        y = point.y + height > parent.height - Tokens.menuOffset ? point.y - height : point.y
        open()
    }
    x: (menuAlignRight ? anchorX - mainColumn.width : anchorX)
        - (submenuOnLeft && openSubmenuEntry ? subColumn.width + Tokens.menuGroupGap : 0)

    // Beside its item without moving the menu, whose items must stay under the pointer: a menu shoved aside by the
    //  window's edge put the submenu's first item where the click was going.  A right-aligned menu hangs from a
    //  button near the right edge, so its submenus open to the left first; others to the right first.
    function openSubmenu(entry, delegate, hovered) {
        if (openSubmenuKey === entryKey(entry))
            return
        // where the menu is, before anything below changes the popup's size
        const topLeft = parent.mapFromItem(mainColumn, 0, 0)
        const itemY = delegate.mapToItem(mainColumn, 0, 0).y
        shownSubmenuGroups = visibleGroups(entry.submenu)
        // laid out before the side is picked: an empty column is only as wide as the narrowest menu
        subColumn.forceLayout()
        const needed = subColumn.width + Tokens.menuGroupGap
        const fitsLeft = topLeft.x - needed >= Tokens.menuOffset
        const fitsRight = topLeft.x + mainColumn.width + needed <= parent.width - Tokens.menuOffset
        // a phone: room on neither side, so it opens over the menu, a step in and down from its item
        const over = !fitsLeft && !fitsRight
        // ... which covers the item, so only a click opens it: opened by the hover it would take that click
        if (over && hovered) {
            closeSubmenu()
            return
        }
        submenuOver = over
        submenuOnLeft = fitsLeft && (menuAlignRight || !fitsRight)
        // its first item level with the item (the submenu's group padding above it), or as far up as it takes to
        //  stay in the window
        const wantedY = itemY - Tokens.menuGroupPadding + (submenuOver ? Tokens.menuItemHeight / 2 : 0)
        const lowestY = parent.height - Tokens.menuOffset - topLeft.y - subColumn.height
        submenuY = Math.max(0, Math.min(wantedY, lowestY))
        openSubmenuEntry = entry
    }
    property bool submenuOver: false
    function closeSubmenu() { openSubmenuEntry = null }

    // runs the entry and closes the whole menu first, so what it opens (a snackbar, a dialog) is not under it
    function activate(entry) {
        close()
        if (entry.onTriggered)
            entry.onTriggered()
        else if (entry.action)
            canvas.trigger(entry.action)
    }

    contentItem: Item {
        implicitWidth: menu.openSubmenuEntry && menu.submenuOver
            ? Math.max(mainColumn.width, Tokens.menuItemHeight / 2 + subColumn.width)
            : mainColumn.width + (menu.openSubmenuEntry ? Tokens.menuGroupGap + subColumn.width : 0)
        implicitHeight: Math.max(mainColumn.height, menu.openSubmenuEntry ? menu.submenuY + subColumn.height : 0)

        MenuColumn {
            id: mainColumn
            popup: menu
            x: menu.submenuOnLeft && menu.openSubmenuEntry ? subColumn.width + Tokens.menuGroupGap : 0
            groups: menu.groupsHidden ? [] : menu.shownGroups
            leading: menu.leadingContent
        }

        MenuColumn {
            id: subColumn
            popup: menu
            visible: !!menu.openSubmenuEntry
            inSubmenu: true
            x: menu.submenuOver ? Tokens.menuItemHeight / 2
                : menu.submenuOnLeft ? 0 : mainColumn.width + Tokens.menuGroupGap
            y: menu.submenuY
            groups: menu.shownSubmenuGroups
        }
    }

    // the groups stacked 2 apart, all as wide as the widest item of any of them
    component MenuColumn: Column {
        id: column
        required property MenuPopup popup
        property var groups: []
        property bool inSubmenu: false
        property Component leading: null
        spacing: Tokens.menuGroupGap
        width: {
            let widest = column.popup.minWidth
            let uncappedWidest = 0
            for (let i = 0; i < children.length; ++i) {
                if (children[i].uncapped)
                    uncappedWidest = Math.max(uncappedWidest, children[i].contentWidth || 0)
                else
                    widest = Math.max(widest, children[i].contentWidth || 0)
            }
            return Math.max(uncappedWidest, Math.min(Tokens.menuMaxWidth, widest))
        }

        // the leading content's surface: first of the menu, last too while no group shows
        Item {
            id: leadingSurface
            visible: column.leading !== null
            readonly property bool uncapped: true
            readonly property real contentWidth: column.leading !== null
                ? leadingLoader.implicitWidth + 2 * Tokens.menuGroupPadding : 0
            width: column.width
            height: column.leading !== null ? leadingLoader.implicitHeight + 2 * Tokens.menuGroupPadding : 0
            MenuSurface {
                anchors.fill: parent
                last: column.groups.length === 0
            }
            Loader {
                id: leadingLoader
                // centred when narrower than the menu (user: the paper tiles centred, not left-aligned)
                x: Math.max(Tokens.menuGroupPadding, (parent.width - leadingLoader.implicitWidth) / 2)
                y: Tokens.menuGroupPadding
                sourceComponent: column.leading
                onLoaded: column.popup.leadingItem = item
            }
        }

        Repeater {
            model: column.groups
            MenuGroup {
                required property var modelData
                required property int index
                width: column.width
                entries: modelData
                canvas: column.popup.canvas
                menu: column.popup
                inSubmenu: column.inSubmenu
                first: index === 0 && column.leading === null
                last: index === column.groups.length - 1
            }
        }
    }
}

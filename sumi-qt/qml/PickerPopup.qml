import QtQuick
import QtQuick.Templates as T
import Sumi

// A picker opened from a tile or a menu item, built like a menu (one group surface): below the tile (or at a
//  point), moved up and left to stay inside the window.  Create Notebook's Cover and Pages pickers, and the
//  home screen's Change Cover (CoverPicker).
T.Popup {
    id: picker
    default property alias pickerContent: pickerBody.data
    readonly property real maxContentWidth: parent ? parent.width - 2 * Tokens.menuOffset - leftPadding - rightPadding : 100000
    readonly property real maxContentHeight: parent ? parent.height - 2 * Tokens.menuOffset
        - 2 * Tokens.menuGroupPadding : 0
    function openBelow(item) {
        anchorPoint = item.mapToItem(parent, 0, item.height + Tokens.menuOffset)
        open()
    }
    function openAt(item, pointX, pointY) {
        anchorPoint = item.mapToItem(parent, pointX, pointY)
        open()
    }
    property point anchorPoint
    parent: T.Overlay.overlay
    modal: true
    dim: false
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    padding: Tokens.menuGroupPadding
    x: Math.max(Tokens.menuOffset, Math.min(anchorPoint.x, parent.width - width - Tokens.menuOffset))
    y: Math.max(Tokens.menuOffset, Math.min(anchorPoint.y, parent.height - height - Tokens.menuOffset))
    implicitWidth: pickerBody.childrenRect.width + leftPadding + rightPadding
    implicitHeight: pickerBody.childrenRect.height + topPadding + bottomPadding
    Shortcut {
        sequence: "Escape"
        enabled: picker.visible
        onActivated: picker.close()
    }
    background: MenuSurface {}
    contentItem: Item { id: pickerBody }
}

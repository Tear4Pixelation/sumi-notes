import QtQuick
import Sumi

// The items of an M3 Expressive FAB menu (androidx FloatingActionButtonMenu, see FabMenu.qml for the
//  motion): pills stacked upwards from this item's bottom right corner, revealed one by one from the
//  bottom while `open`.  Place it with its bottom edge Tokens.fabMenuToButton above the button that opens
//  it.  A tap on an item asks to close (closeRequested), then runs it.
// items: [{text, icon, onTriggered, enabled}], top first.
Item {
    id: fabItems

    property var items: []
    property bool open: false
    signal closeRequested()

    implicitWidth: list.width
    implicitHeight: list.height
    width: implicitWidth
    height: implicitHeight

    // how many items are revealed, counted from the button; Compose animates an Int, which truncates.  Its
    //  spring finishes within one item of the target (visibilityThreshold = 1): a critically damped spring
    //  creeps the last stretch, which held the farthest item back by a good fraction of a second.
    MotionSpring {
        id: stagger
        target: fabItems.open ? fabItems.items.length : 0
        stiffness: Tokens.slowEffectsStiffness
        dampingRatio: Tokens.slowEffectsDamping
        threshold: 1
        settleOnSpeed: false
    }
    readonly property int revealedCount: Math.trunc(stagger.value + 0.001)

    Column {
        id: list
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        spacing: Tokens.fabMenuGap

        Repeater {
            model: fabItems.items
            Item {
                id: entry
                required property var modelData
                required property int index
                readonly property bool itemEnabled: modelData.enabled !== false
                readonly property bool revealed: index >= fabItems.items.length - fabItems.revealedCount
                readonly property real fullWidth: Math.max(Tokens.fabMenuItemHeight,
                    row.implicitWidth + Tokens.fabMenuItemPaddingStart + Tokens.fabMenuItemPaddingEnd)

                MotionSpring {
                    id: widthProgress
                    target: entry.revealed ? 1 : 0
                    stiffness: Tokens.fastSpatialStiffness
                    dampingRatio: Tokens.fastSpatialDamping
                }
                MotionSpring {
                    id: alpha
                    target: entry.revealed ? 1 : 0
                    stiffness: Tokens.fastEffectsStiffness
                    dampingRatio: Tokens.fastEffectsDamping
                    threshold: 0.01
                }

                // the column keeps every item's slot, as Compose's layout places them all
                anchors.right: parent.right
                width: fullWidth
                height: Tokens.fabMenuItemHeight
                visible: alpha.value > 0

                // the pill, as wide as the width progress, from the end edge
                Item {
                    id: pill
                    anchors.right: parent.right
                    width: entry.fullWidth * Math.max(widthProgress.value, 0)
                    height: parent.height
                    opacity: Math.max(0, Math.min(1, alpha.value))
                    clip: true

                    Rectangle {
                        anchors.fill: parent
                        radius: height / 2
                        color: Tokens.fab
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: height / 2
                        color: Tokens.textOnFab
                        opacity: itemMouse.pressed ? Tokens.pressedStateOpacity : itemMouse.containsMouse ? Tokens.hoverStateOpacity : 0
                    }
                    // the content keeps its place against the end edge; the growing pill uncovers it
                    Row {
                        id: row
                        anchors.right: parent.right
                        anchors.rightMargin: Tokens.fabMenuItemPaddingEnd
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: Tokens.fabMenuItemIconGap
                        opacity: entry.itemEnabled ? 1 : Tokens.disabledContentOpacity
                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: entry.modelData.icon || ""
                            size: Tokens.fabMenuItemIconSize
                            color: Tokens.textOnFab
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: entry.modelData.text
                            color: Tokens.textOnFab
                            font.family: Tokens.fontFamily
                            font.pixelSize: Tokens.fabMenuLabelSize
                            font.weight: Font.Medium
                        }
                    }
                    MouseArea {
                        id: itemMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: fabItems.open && entry.itemEnabled
                        onClicked: {
                            fabItems.closeRequested()
                            if (entry.modelData.onTriggered)
                                entry.modelData.onTriggered()
                        }
                    }
                }
            }
        }
    }

}

import QtQuick
import QtQuick.Effects
import Sumi

// M3 Expressive split button (May 2025), after androidx compose material3 SplitButton.kt
//  (SplitButtonLayout, LeadingButton, TrailingButton) and SplitButtonMediumTokens, floating where a FAB
//  goes (docs/agent/qt-spike.md "Split FAB"):
//  - Two buttons 2 apart (BetweenSpace), both 56 tall (Medium).  The outer corners are a FAB's 16, not the
//    split button's full round (user: a pill looked weak at this size); the inner corners 4, 12 while
//    pressed or hovered (InnerCornerCornerSize / InnerPressed..., InnerHovered...).
//  - Leading: the main action, icon + label, 24 padding each side (LeadingButtonLeading/TrailingSpace).
//  - Trailing: a chevron (26) with 15 padding each side, so 56 wide.  It is a toggle: while its menu is
//    open it is checked, its shape a full circle (TrailingInnerSelectedCornerCornerSizePercent 50) and
//    the chevron turned 180 degrees, as in the Compose samples.  What it opens is not the samples'
//    drop-down but a FAB menu's items (FabMenuItems, user decision), stacked above the button.
//  - Shapes move on the DefaultEffects spring (shapeByInteraction).
//  Colours and elevation are the FAB's (primary container, level 3), since it floats over the content.
// Fills its parent (a press anywhere in it closes the menu); the button sits in the bottom right corner,
//  Tokens.fabMargin in (bottomMargin from the bottom).
Item {
    id: splitFab

    property string text: ""
    property string icon: ""
    property var menuItems: []    // FabMenuItems' items
    property bool menuOpen: false
    property real bottomMargin: Tokens.fabMargin   // more where a safe area needs it
    readonly property Item anchorItem: buttons   // the two buttons, for a menu opened from an item (above them)
    signal clicked()

    anchors.fill: parent

    // a press outside closes; only while open
    MouseArea {
        anchors.fill: parent
        enabled: splitFab.menuOpen
        onPressed: splitFab.menuOpen = false
    }
    Shortcut {
        sequence: "Escape"
        enabled: splitFab.menuOpen
        onActivated: splitFab.menuOpen = false
    }

    FabMenuItems {
        anchors.right: buttons.right
        anchors.bottom: buttons.top
        anchors.bottomMargin: Tokens.fabMenuToButton
        items: splitFab.menuItems
        open: splitFab.menuOpen
        onCloseRequested: splitFab.menuOpen = false
    }

    // one half: the FAB colour, its shadow, a state layer, its corners given per side
    component Half: Item {
        id: half
        property real startRadius: 0
        property real endRadius: 0
        property alias hovered: mouse.containsMouse
        property alias pressed: mouse.pressed
        signal tapped()
        height: Tokens.splitFabHeight

        Rectangle {
            id: shape
            anchors.fill: parent
            topLeftRadius: half.startRadius
            bottomLeftRadius: half.startRadius
            topRightRadius: half.endRadius
            bottomRightRadius: half.endRadius
            color: Tokens.fab
            layer.enabled: true
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowColor: Tokens.shadow
                shadowVerticalOffset: Tokens.shadowOffsetY
                shadowBlur: 1.0
                blurMax: Tokens.shadowBlur
            }
        }
        Rectangle {
            anchors.fill: parent
            topLeftRadius: shape.topLeftRadius
            bottomLeftRadius: shape.bottomLeftRadius
            topRightRadius: shape.topRightRadius
            bottomRightRadius: shape.bottomRightRadius
            color: Tokens.textOnFab
            opacity: mouse.pressed ? Tokens.pressedStateOpacity : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: half.tapped()
        }
    }

    Item {
        id: buttons
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Tokens.fabMargin
        anchors.bottomMargin: splitFab.bottomMargin
        width: leading.width + Tokens.splitFabGap + trailing.width
        height: Tokens.splitFabHeight

    Half {
        id: leading
        width: content.implicitWidth + 2 * Tokens.splitFabLeadingPadding
        startRadius: Tokens.fabCorner
        endRadius: leadingCorner.value
        onTapped: splitFab.clicked()

        MotionSpring {
            id: leadingCorner
            target: leading.pressed || leading.hovered ? Tokens.splitFabInnerCornerActive : Tokens.splitFabInnerCorner
            stiffness: Tokens.defaultEffectsStiffness
            dampingRatio: Tokens.defaultEffectsDamping
        }

        Row {
            id: content
            anchors.centerIn: parent
            spacing: Tokens.splitFabIconGap
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: splitFab.icon
                size: Tokens.fabIconSize
                color: Tokens.textOnFab
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: splitFab.text
                color: Tokens.textOnFab
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.fabMenuLabelSize
                font.weight: Font.Medium
            }
        }
    }

    Half {
        id: trailing
        x: leading.width + Tokens.splitFabGap
        width: Tokens.splitFabTrailingWidth
        readonly property bool checked: splitFab.menuOpen
        // checked: a circle (every corner half the height), as the FAB menu's close button
        startRadius: startCorner.value
        endRadius: endCorner.value
        onTapped: splitFab.menuOpen = !splitFab.menuOpen

        MotionSpring {
            id: startCorner
            target: trailing.checked ? Tokens.splitFabHeight / 2
                : trailing.pressed || trailing.hovered ? Tokens.splitFabInnerCornerActive : Tokens.splitFabInnerCorner
            stiffness: Tokens.defaultEffectsStiffness
            dampingRatio: Tokens.defaultEffectsDamping
        }
        MotionSpring {
            id: endCorner
            target: trailing.checked ? Tokens.splitFabHeight / 2 : Tokens.fabCorner
            stiffness: Tokens.defaultEffectsStiffness
            dampingRatio: Tokens.defaultEffectsDamping
        }
        MotionSpring {
            id: chevronTurn
            target: trailing.checked ? 180 : 0
            stiffness: Tokens.defaultEffectsStiffness
            dampingRatio: Tokens.defaultEffectsDamping
        }

        Icon {
            anchors.centerIn: parent
            name: "chevron_up"
            size: Tokens.splitFabChevronSize
            color: Tokens.textOnFab
            rotation: chevronTurn.value
        }
    }

    }
}

import QtQuick
import QtQuick.Window
import Sumi

// A floating toolbar button (Hiki's BarButton): no container, a flat round state layer, a round fill in the
//  selected colors when selected.  Pressing springs it pressWidening wider (corners round -> pressedCorner),
//  held at least minSpringMs so a quick tap still shows it; the toolbar grows with it.
// Shows an icon (Icon: a Material Symbol, or a scribbleres/icons SVG), a color dot (swatch, quick settings), or a thickness preset as a bar
//  of lineWidth (quick settings), dashed or dotted with dashStyle (the selection's line style).
Item {
    id: button

    property string icon: ""
    // a small second glyph after the icon (the tools' overflow, "… ^"): the button is then
    //  overflowButtonWidth wide, the icon and the glyph centred together
    property string trailingIcon: ""
    property color swatch: "transparent"
    property real lineWidth: 0
    property int dashStyle: 0   // the bar's pattern: ScribblePen::DASH_* 0 solid, 1 dashed, 2 dotted
    readonly property bool isSwatch: icon === "" && lineWidth <= 0
    property bool selected: false
    property bool danger: false  // a destructive action: the icon in the error color
    // the hover tooltip (Tooltips.qml): what the button does, and its key when it has one; for a button
    //  that runs a core action these come from CoreAction.tooltip / shortcut, so the words are the ugui
    //  app's translated ones.  Mouse and touchpad only: a finger never shows it
    property string tooltip: ""
    property string shortcut: ""
    signal clicked()
    // a right click or a long press (a swatch's edit menu), only where something listens: a long press
    //  then takes the place of the click
    signal secondaryClicked()
    property bool hasSecondary: false
    // a sideways drag from the button (the navigation bar's zoom), only where something listens: once the
    //  press moves past the drag threshold it is a drag, reported as dx from the press in px, and neither a
    //  click nor a long press
    property bool hasDrag: false
    signal dragStarted()
    signal dragged(real dx)
    signal dragEnded()
    // the whole press reported to a controller (the History panel on Undo / Redo): where it starts (secondary:
    //  the right button), every move in scene px, a long press and the end, in any direction.  A press that
    //  moved past the drag threshold or was held is neither a click nor a secondary click
    property bool tracksPress: false
    signal pressStarted(bool secondary, point scenePos)
    signal pressMoved(point scenePos)
    signal pressHeld()
    signal pressEnded()
    readonly property bool pressDragging: mouse.dragging   // moved past the drag threshold

    property bool springing: false
    property real widening: springing ? Tokens.pressWidening : 0
    Behavior on widening { SpringAnimation { spring: Tokens.pressSpring; damping: Tokens.pressDamping } }
    property real corner: springing ? Tokens.pressedCorner : Tokens.buttonSize / 2
    Behavior on corner { SpringAnimation { spring: Tokens.pressSpring; damping: Tokens.pressDamping } }

    // the spring overshoots below zero on its way back; a button never gets narrower than its slot
    implicitWidth: (trailingIcon !== "" ? Tokens.overflowButtonWidth : Tokens.buttonSize) + Math.max(0, widening)
    implicitHeight: Tokens.buttonSize

    readonly property color contentColor: !enabled ? (Tokens.vibrant ? Tokens.iconOnToolbar : Tokens.disabledContent)
        : selected ? Tokens.iconOnSelected : danger ? Tokens.toolbarDanger : Tokens.iconOnToolbar

    Rectangle {
        anchors.fill: parent
        radius: button.corner
        color: !button.selected ? "transparent" : button.enabled ? Tokens.selectedContainer
            : Qt.alpha(button.contentColor, Tokens.disabledContainerOpacity)
        Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }
    }

    // state layer
    Rectangle {
        anchors.fill: parent
        radius: button.corner
        color: button.contentColor
        opacity: !button.enabled ? 0 : mouse.pressed ? Tokens.pressedStateOpacity
            : mouse.containsMouse ? Tokens.hoverStateOpacity : 0
        Behavior on opacity { NumberAnimation { duration: Tokens.effectsDuration } }
    }

    Icon {
        id: mainIcon
        visible: button.icon !== ""
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: button.trailingIcon !== "" ? -trailingGlyph.width / 2 : 0
        name: button.icon
        size: Tokens.iconSize
        color: button.contentColor
        opacity: button.enabled ? 1 : Tokens.disabledContentOpacity
    }
    Icon {
        id: trailingGlyph
        visible: button.trailingIcon !== ""
        anchors.left: mainIcon.right
        anchors.verticalCenter: parent.verticalCenter
        name: button.trailingIcon
        size: Tokens.overflowChevronSize
        color: button.contentColor
        opacity: button.enabled ? 1 : Tokens.disabledContentOpacity
    }

    Rectangle {
        visible: button.lineWidth > 0 && button.dashStyle <= 0
        anchors.centerIn: parent
        width: Tokens.iconSize
        height: button.lineWidth
        radius: height / 2
        color: button.contentColor
        opacity: button.enabled ? 1 : Tokens.disabledContentOpacity
    }

    // dashed: Tokens.dashCount dashes across the icon's width; dotted: round dots the bar's thickness, as
    //  ScribblePen::dashFor spaces them (a dot every two widths)
    Row {
        visible: button.lineWidth > 0 && button.dashStyle > 0
        anchors.centerIn: parent
        readonly property bool dotted: button.dashStyle === 2
        readonly property int count: dotted ? Math.floor(Tokens.iconSize / (3 * button.lineWidth)) + 1 : Tokens.dashCount
        spacing: dotted ? 2 * button.lineWidth : Tokens.dashGap
        Repeater {
            model: parent.count
            Rectangle {
                width: parent.dotted ? button.lineWidth
                    : (Tokens.iconSize - (Tokens.dashCount - 1) * Tokens.dashGap) / Tokens.dashCount
                height: button.lineWidth
                radius: height / 2
                color: button.contentColor
                opacity: button.enabled ? 1 : Tokens.disabledContentOpacity
            }
        }
    }

    Rectangle {
        visible: button.isSwatch
        anchors.centerIn: parent
        width: Tokens.swatchSize
        height: Tokens.swatchSize
        radius: width / 2
        color: button.swatch
        border.width: 1
        border.color: Tokens.swatchOutline
    }

    TooltipHover {
        target: button
        text: Tooltips.label(button.tooltip, button.shortcut)
        pressed: mouse.pressed
    }

    Timer {
        id: springHold
        interval: Tokens.minSpringMs
        onTriggered: if (!mouse.pressed) button.springing = false
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: button.enabled
        acceptedButtons: button.hasSecondary || button.tracksPress ? Qt.LeftButton | Qt.RightButton : Qt.LeftButton
        property bool longPressed: false
        property bool dragging: false
        property real pressSceneX: 0
        property real pressSceneY: 0
        // keeps the press when the pointer leaves the button sideways
        preventStealing: button.hasDrag || button.tracksPress
        onPressed: mouseEvent => {
            longPressed = false
            dragging = false
            const scenePos = mapToItem(null, mouseEvent.x, mouseEvent.y)
            pressSceneX = scenePos.x
            pressSceneY = scenePos.y
            button.springing = true
            springHold.stop()
            if (button.tracksPress)
                button.pressStarted(mouseEvent.button === Qt.RightButton, scenePos)
        }
        onPositionChanged: mouseEvent => {
            if (button.tracksPress && pressed) {
                const scenePos = mapToItem(null, mouseEvent.x, mouseEvent.y)
                if (!dragging && Math.hypot(scenePos.x - pressSceneX, scenePos.y - pressSceneY)
                        >= Qt.styleHints.startDragDistance)
                    dragging = true
                button.pressMoved(scenePos)
                return
            }
            if (!button.hasDrag || !pressed || longPressed)
                return
            const dx = mapToItem(null, mouseEvent.x, mouseEvent.y).x - pressSceneX
            if (!dragging && Math.abs(dx) >= Qt.styleHints.startDragDistance) {
                dragging = true
                button.dragStarted()
            }
            if (dragging)
                button.dragged(dx)
        }
        onReleased: {
            springHold.restart()
            if (button.tracksPress)
                button.pressEnded()
            else if (dragging)
                button.dragEnded()
        }
        onCanceled: {
            springHold.restart()
            if (button.tracksPress)
                button.pressEnded()
            else if (dragging)
                button.dragEnded()
            dragging = false
        }
        onPressAndHold: mouseEvent => {
            if (dragging)
                return
            if (button.tracksPress) {
                longPressed = true
                button.pressHeld()
                return
            }
            if (button.hasSecondary) {
                longPressed = true
                Haptics.tick("long press")
                button.secondaryClicked()
            }
        }
        onClicked: mouseEvent => {
            if (mouseEvent.button === Qt.RightButton) {
                if (!button.tracksPress)
                    button.secondaryClicked()
            }
            else if (!longPressed && !dragging)
                button.clicked()
        }
    }
}

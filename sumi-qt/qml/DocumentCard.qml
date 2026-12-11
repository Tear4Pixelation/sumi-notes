import QtQuick
import QtQuick.Window
import Sumi

// One document on the home screen: its first page (or its cover: a coloured card with a band along the
//  spine, cover.h) on an A-series preview, the title below, then the date and its tags.  A click opens it,
//  a right click or the "…" button (shown on hover) asks for its menu.
Item {
    id: card

    property string title: ""
    property string meta: ""
    property string path: ""
    property double modified: 0
    property var cover: undefined          // a cover's color, or undefined: the first page shows
    property var coverBand: undefined
    // select mode (docs/agent/ui-floating-bar.md, "Selection marks on cards"): every card shows a badge it can
    //  be picked by, a picked one a ring and a checked badge; a click toggles it (the owner's clicked()) and
    //  there is no menu
    property bool selectMode: false
    property bool checked: false
    signal clicked()
    signal menuRequested(real x, real y)

    readonly property real previewHeight: Math.round(width * Tokens.cardAspect)
    implicitHeight: previewHeight + Tokens.cardTextGap + titleText.implicitHeight + metaText.implicitHeight

    HoverHandler { id: hover }

    Rectangle {
        id: preview
        width: parent.width
        height: card.previewHeight
        radius: Tokens.cardCorner
        color: card.cover !== undefined ? card.cover : Tokens.cardPlaceholder
        clip: true

        // the cover's band along the spine
        Rectangle {
            visible: card.coverBand !== undefined
            width: Tokens.coverBandWidth
            height: parent.height
            color: card.coverBand !== undefined ? card.coverBand : "transparent"
            topLeftRadius: Tokens.cardCorner
            bottomLeftRadius: Tokens.cardCorner
        }

        // no thumbnail (a document never saved by Sumi, or still loading): a document glyph
        Icon {
            anchors.centerIn: parent
            visible: card.cover === undefined && thumbnail.status !== Image.Ready
            name: "ic_menu_document"
            size: Tokens.cardGlyphSize
            color: Tokens.cardGlyph
        }
        Image {
            id: thumbnail
            visible: card.cover === undefined && status === Image.Ready
            anchors.fill: parent
            asynchronous: true
            cache: true
            fillMode: Image.PreserveAspectCrop
            verticalAlignment: Image.AlignTop
            sourceSize.width: Math.round(width * Screen.devicePixelRatio)
            sourceSize.height: Math.round(height * Screen.devicePixelRatio)
            source: card.cover === undefined && card.path !== ""
                ? "image://thumb/" + encodeURIComponent(card.path) + "?" + card.modified : ""
        }
        // rounds the thumbnail's corners: the pane's tone over what lies outside the radius
        PaneCorners {
            anchors.fill: parent
            visible: thumbnail.visible
            radius: Tokens.cardCorner
            color: Tokens.homePane
        }
        Rectangle {
            anchors.fill: parent
            radius: Tokens.cardCorner
            color: "transparent"
            // only a page needs an edge (white paper on a light pane); the placeholder is a tone of its own
            visible: thumbnail.visible
            border.width: 1
            border.color: Tokens.cardOutline
        }

        // state layer
        Rectangle {
            anchors.fill: parent
            radius: Tokens.cardCorner
            color: Tokens.cardHover
            opacity: mouse.pressed ? Tokens.pressedStateOpacity : hover.hovered ? Tokens.hoverStateOpacity : 0
        }

        // select mode: the badge every card shows, checked on a picked one
        Rectangle {
            visible: card.selectMode
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: Tokens.cardBadgeInset
            width: Tokens.cardBadgeSize
            height: width
            radius: width / 2
            color: card.checked ? Tokens.cardBadgeChecked : Tokens.cardBadgeUnchecked
            border.width: card.checked ? 0 : Tokens.cardBadgeBorder
            border.color: Tokens.cardBadgeOutline
            Icon {
                visible: card.checked
                anchors.centerIn: parent
                name: "ic_menu_accept"
                size: Tokens.cardBadgeIconSize
                color: Tokens.iconOnCardBadge
            }
        }

        // the menu button, revealed on hover
        Item {
            id: menuButton
            visible: hover.hovered && !card.selectMode
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Tokens.cardTextGap
            width: Tokens.sectionHeaderButtonSize
            height: width
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: Tokens.homePane
            }
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: Tokens.homeTitle
                opacity: menuMouse.pressed ? Tokens.pressedStateOpacity : menuMouse.containsMouse ? Tokens.hoverStateOpacity : 0
            }
            Icon {
                anchors.centerIn: parent
                name: "ic_menu_overflow"
                size: Tokens.sectionHeaderIconSize
                color: Tokens.homeTitle
            }
        }
    }

    // picked in select mode: a ring just outside the preview
    Rectangle {
        visible: card.selectMode && card.checked
        x: preview.x - Tokens.cardRingWidth
        y: preview.y - Tokens.cardRingWidth
        width: preview.width + 2 * Tokens.cardRingWidth
        height: preview.height + 2 * Tokens.cardRingWidth
        radius: Tokens.cardCorner + Tokens.cardRingWidth
        color: "transparent"
        border.width: Tokens.cardRingWidth
        border.color: Tokens.cardSelectedRing
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: event => {
            if (event.button === Qt.RightButton && !card.selectMode)
                card.menuRequested(event.x, event.y)
            else if (event.button === Qt.LeftButton)
                card.clicked()
        }
        onPressAndHold: event => {
            if (!card.selectMode) {
                Haptics.tick("long press")
                card.menuRequested(event.x, event.y)
            }
        }
    }
    // above the card's own area, so the button takes its presses
    MouseArea {
        id: menuMouse
        x: preview.x + menuButton.x
        y: preview.y + menuButton.y
        width: menuButton.width
        height: menuButton.height
        enabled: menuButton.visible
        hoverEnabled: true
        onClicked: card.menuRequested(x, y + height)
    }

    Text {
        id: titleText
        anchors.top: preview.bottom
        anchors.topMargin: Tokens.cardTextGap
        width: parent.width
        text: card.title
        elide: Text.ElideRight
        color: Tokens.homeTitle
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.cardTitleSize
        font.weight: Font.Medium
    }
    Text {
        id: metaText
        anchors.top: titleText.bottom
        width: parent.width
        text: card.meta
        elide: Text.ElideRight
        color: Tokens.homeSubtle
        font.family: Tokens.fontFamily
        font.pixelSize: Tokens.cardMetaSize
    }
}

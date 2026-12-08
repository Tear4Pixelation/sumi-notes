import QtQuick
import Sumi

// A field as a segment of its own (Hiki's HikiMenuScope.field / MenuFieldSegment, the user's "detached item
//  that is fully round"): a stadium in the field colour with the menu's shadow, 56 high, its content laid
//  out by the owner (a text field, a number with - and +).  Same look as TagMenu's search segment.
Item {
    id: segment

    default property alias content: holder.data

    width: Tokens.penMenuWidth
    height: Tokens.menuSearchFieldHeight

    MenuSurface {
        anchors.fill: parent
        color: Tokens.menuSearchContainer
        topLeftRadius: height / 2
        topRightRadius: height / 2
        bottomLeftRadius: height / 2
        bottomRightRadius: height / 2
    }

    Item {
        id: holder
        anchors.fill: parent
    }
}

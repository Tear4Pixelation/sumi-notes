import QtQuick
import QtQuick.Dialogs
import Sumi

// The cover swatches, as the ugui popup (createCoverSwatchGrid, newdocdialog.cpp): each preset drawn as the
//  cover it makes, the picked one ringed, then "Custom Color…" (any opaque color; the band is generated from
//  it, cover.h).  Create Notebook's Cover tile, and a card's Change Cover (allowNone: "No Cover" too, as the
//  ugui ChangeCoverDialog offers; the library then shows the first page).  `picked` gives the seed, or a
//  transparent color for no cover.
PickerPopup {
    id: coverPicker

    required property SumiCanvas canvas
    property var covers: []          // [{seed, band}] (SumiCanvas.newNotebookDefaults().covers)
    property color seed: "transparent"
    property bool allowNone: false
    signal picked(color seed)

    Column {
        spacing: Tokens.coverSwatchSpacing
        Grid {
            columns: Tokens.coverSwatchColumns
            spacing: Tokens.coverSwatchSpacing
            Repeater {
                model: coverPicker.covers
                Item {
                    id: swatch
                    required property var modelData
                    readonly property bool current: Qt.colorEqual(modelData.seed, coverPicker.seed)
                    width: Tokens.coverSwatchWidth + 2 * Tokens.swatchRingWidth
                    height: Tokens.coverSwatchHeight + 2 * Tokens.swatchRingWidth
                    Rectangle {
                        anchors.fill: parent
                        radius: Tokens.coverSwatchCorner + Tokens.swatchRingWidth
                        color: "transparent"
                        border.width: Tokens.swatchRingWidth
                        border.color: swatch.current ? Tokens.swatchSelectedRing : "transparent"
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: Tokens.coverSwatchWidth
                        height: Tokens.coverSwatchHeight
                        radius: Tokens.coverSwatchCorner
                        color: swatch.modelData.seed
                        clip: true
                        Rectangle {
                            width: Tokens.coverSwatchBandWidth
                            height: parent.height
                            color: swatch.modelData.band
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            coverPicker.close()
                            coverPicker.picked(swatch.modelData.seed)
                        }
                    }
                }
            }
        }
        Row {
            DialogButton {
                visible: coverPicker.allowNone
                text: qsTr("No Cover")
                tint: Tokens.menuAction
                onClicked: {
                    coverPicker.close()
                    coverPicker.picked("transparent")
                }
            }
            DialogButton {
                text: qsTr("Custom Color…")
                tint: Tokens.menuAction
                onClicked: {
                    coverPicker.close()
                    customColorDialog.selectedColor = coverPicker.seed.a > 0 ? coverPicker.seed
                        : coverPicker.covers.length ? coverPicker.covers[0].seed : "white"
                    customColorDialog.open()
                }
            }
        }
    }
    ColorDialog {
        id: customColorDialog
        title: qsTr("Cover Color")
        // a cover is one opaque color; the band is generated from it (cover.h)
        onAccepted: coverPicker.picked(Qt.rgba(selectedColor.r, selectedColor.g, selectedColor.b, 1))
    }
}

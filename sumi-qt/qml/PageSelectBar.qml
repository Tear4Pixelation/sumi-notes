import QtQuick
import Sumi

// The Pages view's select bar (docs/agent/page-management.md; the floating action bar of
//  docs/agent/ui-floating-bar.md, drawn as Hiki's connected surfaces like the other floating toolbars): the
//  count, then Delete, Export PDF, Export Notebook (svgz) and Export PNG, then Done - last, always enabled.
//  The count's label has a fixed width so the buttons never slide; buttons that would do nothing with no
//  page selected are disabled, not hidden.  Main.qml floats it over the canvas beside the sidebar's panel.
Row {
    id: bar

    required property PagesController controller

    spacing: Tokens.segmentGap

    ToolbarSegment {
        joinRight: true
        Item {
            width: Tokens.pageSelectLabelWidth
            height: Tokens.buttonSize
            Text {
                anchors.fill: parent
                anchors.leftMargin: Tokens.rowPaddingH
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                text: bar.controller.count > 0 ? qsTr("%1 selected").arg(bar.controller.count) : qsTr("Select pages")
                color: Tokens.selectBarText
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
        }
    }

    ToolbarSegment {
        joinLeft: true
        joinRight: true
        BarButton {
            icon: "ic_menu_discard"
            danger: true
            // the ugui Pages view's select bar labels (sidebar.cpp)
            tooltip: bar.controller.canvas.translate("Delete")
            enabled: bar.controller.count > 0
            onClicked: bar.controller.deletePages(bar.controller.selectedPageNums())
        }
        BarButton {
            icon: "ic_menu_duplicate"
            tooltip: qsTr("Duplicate")
            enabled: bar.controller.count > 0
            onClicked: bar.controller.duplicatePages(bar.controller.selectedPageNums())
        }
        BarButton {
            icon: "ic_menu_pdf"
            tooltip: bar.controller.canvas.translate("Export PDF")
            enabled: bar.controller.count > 0
            onClicked: bar.controller.exportPages(0, bar.controller.selectedPageNums())
        }
        BarButton {
            icon: "ic_menu_share"
            tooltip: bar.controller.canvas.translate("Export Native")
            enabled: bar.controller.count > 0
            onClicked: bar.controller.exportPages(1, bar.controller.selectedPageNums())
        }
        BarButton {
            icon: "ic_menu_image"
            tooltip: bar.controller.canvas.translate("Export PNG")
            enabled: bar.controller.count > 0
            onClicked: bar.controller.exportPages(2, bar.controller.selectedPageNums())
        }
    }

    ToolbarSegment {
        joinLeft: true
        BarButton {
            icon: "ic_menu_cancel"
            tooltip: bar.controller.canvas.translate("Done")
            onClicked: bar.controller.exit()
        }
    }
}

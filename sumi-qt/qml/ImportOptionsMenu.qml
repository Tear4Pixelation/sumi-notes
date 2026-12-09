import QtQuick
import Sumi

// The import choices the ugui library's Import popup carries under its formats (tagdoclist.cpp, the
//  importFab popup; docs/agent/noteful-import.md): whether a Noteful export's folders become tags, and a cap
//  on the memory a PDF or Noteful import may take on top of what Sumi already uses (PdfImport::MemoryBudget;
//  pages that would not fit come out at a lower resolution).  The same config keys as ugui - notefulFolderTags,
//  importLimitMemory, importMemoryLimitMB - each written at once; a toggle keeps the menu open, as there.
//  Opened from the home screen's split FAB menu, above the FAB.
MenuPanel {
    id: menu

    required property SumiCanvas canvas

    // the ugui combo's choices: 128 MB is about the least that still imports a page at 300 DPI, 2 GB about the
    //  most any iPad allows an app
    readonly property var limitsMB: [128, 256, 512, 1024, 2048]
    property bool folderTags: true
    property bool limitOn: false
    property int limitMB: 512

    // its bottom right corner over `item`'s top right, growing upwards when the limits show
    property real bottomY: 0
    function openAbove(item) {
        folderTags = canvas.configInt("notefulFolderTags", 1) !== 0
        limitOn = canvas.configInt("importLimitMemory", 0) !== 0
        // the choice nearest the configured limit is the one in force, as ugui makes it (a limit set by hand
        //  must not show one value while another applies)
        const configured = canvas.configInt("importMemoryLimitMB", 512)
        let nearest = limitsMB[0]
        for (const choice of limitsMB) {
            if (Math.abs(choice - configured) < Math.abs(nearest - configured))
                nearest = choice
        }
        if (nearest !== configured)
            canvas.setConfigInt("importMemoryLimitMB", nearest)
        limitMB = nearest
        const corner = item.mapToItem(parent, item.width, 0)
        anchorX = corner.x
        alignRight = true
        bottomY = corner.y - Tokens.menuOffset
        anchorY = bottomY - implicitHeight
        open()
    }
    onImplicitHeightChanged: if (visible) anchorY = bottomY - implicitHeight

    function limitLabel(megabytes) {
        return megabytes < 1024 ? qsTr("%1 MB").arg(megabytes) : qsTr("%1 GB").arg(megabytes / 1024)
    }

    MenuSegment {
        first: true
        last: !menu.limitOn
        label: qsTr("Import options")
        MenuCheckRow {
            width: parent.width
            text: menu.canvas.translate("Folders as tags")
            tooltip: qsTr("A Noteful export's folders become tags on the notebooks in them")
            checkable: true
            checked: menu.folderTags
            onClicked: {
                menu.folderTags = !menu.folderTags
                menu.canvas.setConfigInt("notefulFolderTags", menu.folderTags ? 1 : 0)
            }
        }
        MenuCheckRow {
            width: parent.width
            text: menu.canvas.translate("Limit memory")
            tooltip: qsTr("Pages of a PDF or Noteful import that would not fit come out at a lower resolution")
            checkable: true
            checked: menu.limitOn
            menuBottom: !menu.limitOn
            onClicked: {
                menu.limitOn = !menu.limitOn
                menu.canvas.setConfigInt("importLimitMemory", menu.limitOn ? 1 : 0)
            }
        }
    }

    // the limit, only while it is on (ugui indents its combo under the checkbox and hides it otherwise)
    MenuSegment {
        visible: menu.limitOn
        last: true
        label: qsTr("Memory limit")
        Repeater {
            model: menu.limitsMB
            MenuCheckRow {
                required property int modelData
                required property int index
                width: parent.width
                text: menu.limitLabel(modelData)
                checkable: true
                checked: menu.limitMB === modelData
                menuBottom: index === menu.limitsMB.length - 1
                onClicked: {
                    menu.limitMB = modelData
                    menu.canvas.setConfigInt("importMemoryLimitMB", modelData)
                }
            }
        }
    }
}

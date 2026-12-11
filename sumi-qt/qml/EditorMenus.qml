import QtQuick
import QtQuick.Window
import Sumi

// The editor's menus, with what the ugui ones hold (docs/agent/top-tab-bar.md, "Overflow menu cleanup";
//  mainwindow.cpp createViewPopup, addMenuActions, AddPageMenu).  Entries name the core's actions, so a
//  title, a shortcut and whether an item is on or available come from the core; an action that opens a
//  ugui dialog runs, and the Qt UI tells that the dialog is not here yet (Main.qml, notice).
// Left out on purpose, because the Qt UI has no ugui chrome: Status Bar, Testing.
//  Editing a layout (right click or long press on a chooser tile, "New layout") opens layoutEditor, the Page
//  Setup dialog in layout mode.
Item {
    id: menus

    required property SumiCanvas canvas
    required property Window hostWindow
    property var layoutEditor: null   // PageSetupDialog: openLayout(layout, customIdx, title)

    readonly property bool mobile: Qt.platform.os === "ios" || Qt.platform.os === "android"

    property alias view: viewMenu
    property alias overflow: overflowMenu
    property alias addPage: addPageMenu
    property alias insert: insertMenu

    // opens `menu` below `button`, or closes it when it is the one open (a second press on its button)
    function toggle(menu, button, alignRight) {
        if (menu.visible)
            menu.close()
        else
            menu.openBelow(button, alignRight)
    }
    // a menu from a floating toolbar's button: under the toolbar, not the button (which sits inside its
    //  padding, so the menu touched the toolbar's edge), right edges aligned, the floating sidebar's gap below
    function toggleBelowToolbar(menu, toolbar) {
        if (menu.visible)
            menu.close()
        else
            menu.openBelow(toolbar, true, Tokens.toolbarMenuGap)
    }

    MenuPopup {
        id: viewMenu
        canvas: menus.canvas
        groups: [
            [ { action: "actionPrevious_View", icon: "ic_menu_back" },
              { action: "actionNext_View", icon: "ic_menu_forward" } ],
            [ { action: "actionZoom_In" },
              { action: "actionZoom_Out" },
              { action: "actionReset_Zoom" },
              { action: "actionZoom_Width" },
              { action: "actionZoom_All" } ],
            // fullscreen is the Qt window's: the core's action would ask SDL, which has no window here
            [ { text: qsTr("Fullscreen"), icon: "ic_menu_fullscreen", trailing: "F11",
                checked: () => menus.hostWindow.visibility === Window.FullScreen,
                onTriggered: () => menus.toggleFullscreen() },
              { action: "actionInvertColors", icon: "ic_menu_visible" },
              // Settings > Pen & Touch > One finger as the switch people flip while working (pencil put down,
              //  reading with a finger): on = one finger draws (2), off = it scrolls (1)
              { text: qsTr("Draw with Finger"), icon: "ic_menu_draw",
                checked: () => menus.canvas.configInt("singleTouchMode", 2) === 2,
                onTriggered: () => menus.canvas.setPref("singleTouchMode", "int",
                    menus.canvas.configInt("singleTouchMode", 2) === 2 ? 1 : 2) } ],
            // the core's split toggle (Ctrl+T, checked while split) and its four layouts (SplitPanes.qml)
            [ { action: "actionSplitView", icon: "ic_menu_split_lr" },
              { text: qsTr("Split Layout"), icon: "ic_menu_split_tb", submenu: [
                  [ { action: "actionSplitV12", icon: "ic_menu_split_lr" },
                    { action: "actionSplitV21", icon: "ic_menu_split_rl" },
                    { action: "actionSplitH12", icon: "ic_menu_split_tb" },
                    { action: "actionSplitH21", icon: "ic_menu_split_bt" } ] ] } ]
        ]
    }

    function toggleFullscreen() {
        hostWindow.visibility = hostWindow.visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen
    }

    MenuPopup {
        id: overflowMenu
        canvas: menus.canvas
        groups: [
            [ { text: qsTr("Export"), icon: "ic_menu_share", submenu: [
                  [ { action: "actionExport_PDF", visible: !menus.mobile },
                    { action: "actionSend_PDF", visible: menus.mobile },
                    { action: "actionSend_HTML", visible: menus.mobile },
                    { action: "actionSend_Page", visible: menus.mobile },
                    { action: "actionExport_PNG" } ],
                  [ { action: "actionSave_As" } ] ] },
              { action: "actionShare_Document", icon: "ic_menu_people" },
              // the ugui Whiteboard submenu, here for the whole session (ugui shows it only once a second
              //  user is there; Sync View and View Master stay dimmed until then, as the core enables them)
              { text: qsTr("Whiteboard"), icon: "ic_menu_people", visible: menus.canvas.whiteboardState !== 0,
                submenu: [
                  [ { action: "actionSyncInfo" },
                    { action: "actionViewSync" },
                    { action: "actionViewSyncMaster" },
                    { action: "actionSendImmed" } ],
                  [ { text: qsTr("Disconnect"), icon: "ic_menu_cancel", danger: true,
                      onTriggered: () => menus.canvas.disconnectWhiteboard() } ] ] } ],
            [ { action: "actionPage_Setup", icon: "ic_menu_document" },
              { action: "actionDuplicate_Page", icon: "ic_menu_duplicate" },
              { action: "actionConvert_Subpage", icon: "ic_menu_pages" },
              { action: "actionChange_Margin", icon: "ic_menu_stretch" } ],
            [ { action: "actionTheme", icon: "ic_menu_add_color" },
              { action: "actionPreferences", icon: "ic_menu_settings", onTriggered: () => menus.hostWindow.openSettings() } ],
            [ { action: "actionDelete_Page", icon: "ic_menu_discard", danger: true } ]
        ]
    }

    // the ugui Add Page popup: the paper chooser first (a tap adds a page with that layout after the current
    //  one, the core's AddPageMenu path, one undo step), then the page actions.  The chooser's full grid hides
    //  the actions while it shows, for the room
    MenuPopup {
        id: addPageMenu
        canvas: menus.canvas
        groupsHidden: !!(leadingItem && leadingItem.gridShown)
        leadingContent: Component {
            PaperChooser {
                canvas: menus.canvas
                colors: "doc"
                maxHeight: addPageMenu.leadingMaxHeight
                maxWidth: addPageMenu.leadingMaxWidth
                editable: menus.layoutEditor !== null
                onPicked: layout => {
                    addPageMenu.close()
                    menus.canvas.addPageWithLayout(layout)
                }
                // the ugui editLayout's titles: a custom layout is edited in place, anything else is copied
                onEditRequested: (layout, customIdx, description) => {
                    addPageMenu.close()
                    menus.layoutEditor.openLayout(layout, customIdx, customIdx >= 0 ? qsTr("Edit Layout")
                        : layout === "" ? qsTr("New Layout") : qsTr("New Layout from %1").arg(description))
                }
            }
        }
        groups: [
            [ { action: "actionDuplicate_Page", icon: "ic_menu_duplicate" },
              { action: "actionNew_Page_After", icon: "ic_menu_append_page" },
              { action: "actionNew_Page_Before", icon: "ic_menu_last_page" } ],
            [ { action: "actionScan_Page", icon: "ic_menu_add_doc" },
              { action: "actionInsertDocument", icon: "ic_menu_file_plus" },
              { action: "actionInsert_PDF", icon: "ic_menu_pdf" } ]
        ]
    }

    MenuPopup {
        id: insertMenu
        canvas: menus.canvas
        groups: [
            [ { action: "actionAddPatch", icon: "ic_menu_toggle_ruled" },
              { action: "actionAddAxesPatch", icon: "ic_menu_shape_line" } ],
            [ { action: "actionAddScan", icon: "ic_menu_add_doc" },
              { action: "actionAddNativeDocument", icon: "ic_menu_file_plus" },
              { action: "actionAddDocument", icon: "ic_menu_pdf" },
              { action: "actionAddPhoto", icon: "ic_menu_add_pic" } ]
        ]
    }
}

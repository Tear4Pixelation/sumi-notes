import QtQml
import QtQuick
import QtQuick.Window
import Sumi

// The editor screen (docs/agent/qt-spike.md): the top bar with the tabs, the canvas under it, and floating
//  over the canvas the toolbar row - page tools at the left, the tools and history in the middle, adding
//  and saving at the right (the ugui desktop toolbar's three panels) - plus the selection popup, the page
//  indicator and the snackbar.
Window {
    id: window
    width: 1100
    height: 820
    visible: true
    title: qsTr("Sumi")
    color: Tokens.canvas

    // the app's theme setting picks the scheme (MaterialColors: light or dark from the one seed)
    Binding {
        target: MaterialColors
        property: "dark"
        value: !canvas.lightTheme
        when: canvas.ready
    }

    TopBar {
        id: topBar
        canvas: canvas
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        viewMenuOpen: menus.view.visible
        overflowMenuOpen: menus.overflow.visible
        onHomeClicked: snackbar.show(qsTr("The library isn't in the Qt UI yet"))
        onViewClicked: button => menus.toggle(menus.view, button, true)
        onOverflowClicked: button => menus.toggle(menus.overflow, button, true)
    }

    SumiCanvas {
        id: canvas
        anchors.top: topBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        onNotice: text => snackbar.show(text)
    }

    // the floating UI, in the canvas's coordinates (the selection popup's position is the canvas's)
    Item {
        id: overCanvas
        anchors.fill: canvas
        visible: canvas.ready

        // page tools: the sidebar, paste
        ToolbarSegment {
            anchors.left: parent.left
            anchors.leftMargin: Tokens.toolbarMargin
            y: Tokens.toolbarTopMargin
            BarButton {
                icon: "ic_menu_sidebar_left"
                onClicked: snackbar.show(qsTr("The sidebar isn't in the Qt UI yet"))
            }
            BarButton {
                icon: "ic_menu_paste"
                enabled: pasteAction.enabled
                onClicked: pasteAction.trigger()
                CoreAction { id: pasteAction; canvas: canvas; name: "actionPaste" }
            }
        }

        FloatingToolbar {
            canvas: canvas
            anchors.horizontalCenter: parent.horizontalCenter
            y: Tokens.toolbarTopMargin
        }

        // adding and keeping: tags, Add Page, the "+" menu, Save
        ToolbarSegment {
            anchors.right: parent.right
            anchors.rightMargin: Tokens.toolbarMargin
            y: Tokens.toolbarTopMargin
            BarButton {
                icon: "ic_tag"
                onClicked: snackbar.show(qsTr("Tags aren't in the Qt UI yet"))
            }
            BarButton {
                id: addPageButton
                icon: "ic_menu_file_plus"
                selected: menus.addPage.visible
                onClicked: menus.toggle(menus.addPage, addPageButton, true)
            }
            BarButton {
                id: insertButton
                icon: "ic_menu_plus"
                selected: menus.insert.visible
                onClicked: menus.toggle(menus.insert, insertButton, true)
            }
            BarButton {
                icon: "ic_menu_save"
                enabled: saveAction.enabled
                onClicked: saveAction.trigger()
                CoreAction { id: saveAction; canvas: canvas; name: "actionSave" }
            }
        }

        SelectionBar {
            canvas: canvas
        }

        PageIndicator {
            canvas: canvas
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: Tokens.toolbarMargin
        }

        Snackbar {
            id: snackbar
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Tokens.snackbarMargin
        }
    }

    EditorMenus {
        id: menus
        canvas: canvas
        hostWindow: window
    }

    // --- keyboard: the core's own shortcuts (MainWindow::shortcuts), since it sees no keys.  The few whose
    //  action needs the SDL window it does not have run the Qt window's version instead.
    readonly property var shortcutOverrides: ({
        actionFullscreen: () => menus.toggleFullscreen(),
        actionExit: () => Qt.quit()
    })
    readonly property var coreShortcuts: canvas.ready ? canvas.shortcuts() : []
    Instantiator {
        model: window.coreShortcuts
        delegate: Shortcut {
            required property var modelData
            sequence: modelData.key
            onActivated: {
                const override = window.shortcutOverrides[modelData.action]
                if (override)
                    override()
                else
                    canvas.trigger(modelData.action)
            }
        }
    }
    // Linux's redo, unless the core already has the key (a key listed twice is ambiguous and fires nothing)
    Shortcut {
        enabled: !window.coreShortcuts.some(entry => entry.key === "Ctrl+Shift+Z")
        sequence: "Ctrl+Shift+Z"
        onActivated: canvas.trigger("actionRedo")
    }
}

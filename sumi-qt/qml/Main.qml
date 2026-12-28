import QtQml
import QtQuick
import QtQuick.Window
import Sumi

// The editor screen (docs/agent/qt-spike.md): the top bar with the tabs, the canvas under it, and floating
//  over the canvas the toolbar row - page tools at the left, the tools and history in the middle, adding
//  and saving at the right (the ugui desktop toolbar's three panels) - plus the selection popup, the page
//  indicator and the snackbar.  The sidebar, pinned, is Hiki's frame: a column on the window surface,
//  which then also shows around the bar, and the canvas a rounded pane beside it; floating, a panel over
//  the canvas below the toolbar row.
Window {
    id: window
    width: 1100
    height: 820
    readonly property bool mobile: Qt.platform.os === "ios" || Qt.platform.os === "android"
    // iOS/Android: the whole UIWindow (it follows the window as iPadOS resizes it), not the desktop's 1100 x 820.
    //  ExpandedClientAreaHint draws under the status bar, edge to edge as the ugui app: Qt then keeps the
    //  maximized geometry at the full window and sets UIStatusBarStyleDefault, whose text follows the window's
    //  light/dark style (qioswindow.mm setWindowState, qiosviewcontroller.mm updateStatusBarProperties).  The
    //  safe area is then the UI's to keep clear (safeArea below)
    visibility: mobile ? Window.Maximized : Window.AutomaticVisibility
    flags: mobile ? (Qt.Window | Qt.ExpandedClientAreaHint) : Qt.Window
    visible: true
    title: qsTr("Sumi")
    // the sidebar's state, kept where the ugui sidebar keeps it (sidebarVisible/Pinned/Left/View)
    property bool sidebarOpen: false
    property bool sidebarPinned: true
    property bool sidebarOnLeft: true
    property string sidebarView: "outline"
    // the phone layout (docs/agent/qt-spike.md, "Phone layout"): below Tokens.compactWidthMax the sidebar is a
    //  modal drawer, never pinned; the toolbar row is three joined toolbars; Undo / Redo are on the
    //  navigation bar; the quick settings are a swatch and a menu
    readonly property bool compact: width < Tokens.compactWidthMax
    // the dialogs' margins follow it (Tokens.compactWindow)
    Binding { target: Tokens; property: "windowWidth"; value: window.width }
    readonly property real toolbarEdge: compact ? Tokens.compactToolbarMargin : Tokens.toolbarMargin
    readonly property bool framed: sidebarOpen && sidebarPinned && !compact
    // the drawer follows sidebarOpen while compact; closed by a tap on the scrim, a swipe or a pick, it
    //  closes the sidebar
    readonly property bool sidebarDrawerWanted: compact && sidebarOpen && !homeShown && canvas.ready
    onSidebarDrawerWantedChanged: sidebarDrawerWanted ? sidebarDrawer.open() : sidebarDrawer.close()
    // the home screen (the library) over the editor; a start shows it unless the last document reopens
    property bool homeShown: false
    // going to the library is a save point, as in the ugui app: otherwise the document stayed modified there,
    //  lost to a crash, and renaming or deleting it from the library left it open to be saved back later
    onHomeShownChanged: if (homeShown && canvas.ready) canvas.saveShownDocuments()
    // the close button and Exit (Ctrl+Q, through window.close()) quit as the ugui app does (maybeQuit): named
    //  documents are saved, an untitled modified one asks Save/Discard/Cancel and Cancel keeps the app open.
    //  SIGTERM quits without this (main.cpp) and the core's shutdown saves everything instead
    onClosing: close => { close.accepted = canvas.requestQuit() }
    function loadSidebarState() {
        // a phone never starts with the drawer over the page
        sidebarOpen = !compact && canvas.configInt("sidebarVisible", 0) !== 0
        sidebarPinned = canvas.configInt("sidebarPinned", 1) !== 0
        sidebarOnLeft = canvas.configInt("sidebarLeft", 1) !== 0
        // the ugui view enum: OUTLINE 0, LAYERS 1, PAGES 2, TABS 3; the Tabs view shows only with the top bar off (ugui: the bar replaces it)
        sidebarView = sidebarViewNames[canvas.configInt("sidebarView", 0)] || "outline"
    }
    readonly property var sidebarViewNames: ["outline", "layers", "pages", "tabs"]
    onSidebarOpenChanged: if (canvas.ready) canvas.setConfigInt("sidebarVisible", sidebarOpen ? 1 : 0)
    onSidebarPinnedChanged: if (canvas.ready) canvas.setConfigInt("sidebarPinned", sidebarPinned ? 1 : 0)
    onSidebarOnLeftChanged: if (canvas.ready) canvas.setConfigInt("sidebarLeft", sidebarOnLeft ? 1 : 0)
    onSidebarViewChanged: {
        if (canvas.ready)
            canvas.setConfigInt("sidebarView", Math.max(0, sidebarViewNames.indexOf(sidebarView)))
        // leaving the Pages view ends its select mode (closing the sidebar does not)
        if (sidebarView !== "pages")
            pagesController.exit()
    }

    // the Pages view's select mode and actions, for both sidebars and the select bar
    PagesController {
        id: pagesController
        canvas: canvas
        onNotice: text => snackbar.show(text)
    }

    color: framed || homeShown ? Tokens.windowFrame : Tokens.canvas
    Behavior on color { ColorAnimation { duration: Tokens.effectsDuration } }

    // the app's theme setting picks the scheme (MaterialColors: light or dark from the one seed)
    Binding {
        target: MaterialColors
        property: "dark"
        value: !canvas.lightTheme
        when: canvas.ready
    }
    // iOS: the status bar's text, over the app's own background, follows the theme (iosplatform.mm)
    readonly property bool darkAppearance: canvas.ready && !canvas.lightTheme
    onDarkAppearanceChanged: canvas.applySystemAppearance(darkAppearance)
    Component.onCompleted: canvas.applySystemAppearance(darkAppearance)

    // Keep screen on while writing (config keepScreenOn, mobile): the idle timer is off while a document is open,
    //  not on the home screen (the ugui app's SDL_DisableScreenSaver was for as long as it ran)
    property int keepAwakeRevision: 0
    Connections {
        target: canvas
        function onPrefsChanged() { window.keepAwakeRevision++ }
    }
    readonly property bool keepAwake: keepAwakeRevision >= 0 && canvas.ready && !homeShown
        && canvas.configInt("keepScreenOn", 0) !== 0
    onKeepAwakeChanged: canvas.setKeepAwake(keepAwake)

    // The window's safe area (Qt 6.9+ SafeArea; 0 on desktop): the status bar, a portrait iPhone's notch, the
    //  home indicator.  As in the ugui app (docs/agent/document-library.md, "Top inset") the top bar takes the top
    //  inset as padding above itself, its surface reaching under the status bar, and nothing below it takes any;
    //  the bottom edge keeps the home indicator clear as the maximized window did before, except for the
    //  home screen and the pane beside a pinned sidebar, which go under it and pad their own controls.  The
    //  iPadOS 26 window controls are not part of it (iosplatform.mm): the top bar's leading padding adds them
    Item {
        id: safeArea
        anchors.fill: parent
        readonly property real marginTop: SafeArea.margins.top
        readonly property real marginLeft: SafeArea.margins.left
        readonly property real marginRight: SafeArea.margins.right
        readonly property real marginBottom: SafeArea.margins.bottom
    }

    TopBar {
        id: topBar
        canvas: canvas
        insetTop: safeArea.marginTop
        insetLeft: safeArea.marginLeft + canvas.windowControlsLeading
        insetRight: safeArea.marginRight
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        viewMenuOpen: menus.view.visible
        overflowMenuOpen: menus.overflow.visible
        homeSelected: window.homeShown
        // home again goes back to the document, if one is open
        onHomeClicked: window.homeShown = !window.homeShown || canvas.tabs.length === 0
        onHomeMenuRequested: button => recentMenu.openFor(button)
        onTabClicked: window.homeShown = false
        onTabMenuRequested: (index, chip) => {
            tabMenu.tabIndex = index
            tabMenu.chip = chip
            tabMenu.openBelow(chip, false, Tokens.menuOffset)
        }
        onTabDragInBar: splitPanes.cancelTabDrop()
        onViewClicked: button => menus.toggle(menus.view, button, true)
        onOverflowClicked: button => menus.toggle(menus.overflow, button, true)
        // a tab dragged onto the canvas splits it (SplitPanes.qml); not over the home screen
        onTabDragMoved: (index, scenePos) => { if (!window.homeShown) splitPanes.previewTabDrop(scenePos) }
        onTabDropped: (index, scenePos) => {
            if (window.homeShown)
                return
            splitPanes.dropTab(index, scenePos)
        }
    }

    // pinned: the column beside the canvas pane
    Sidebar {
        id: pinnedSidebar
        visible: window.framed
        anchors.top: topBar.bottom
        anchors.bottom: parent.bottom
        // the home indicator counts toward the sidebar's own bottom padding, as in the library's rail
        anchors.bottomMargin: Math.max(0, safeArea.marginBottom - Tokens.sidebarPaddingBottom)
        x: window.sidebarOnLeft ? 0 : window.width - width
        width: Tokens.sidebarWidth
        canvas: canvas
        textDialog: textDialog
        pagesController: pagesController
        pinned: true
        onLeft: window.sidebarOnLeft
        view: window.sidebarView
        onViewPicked: picked => window.sidebarView = picked
        onPinToggled: window.sidebarPinned = false
        onLibraryRequested: window.homeShown = true
        onSideToggled: window.sidebarOnLeft = !window.sidebarOnLeft
        onCloseClicked: window.sidebarOpen = false
    }

    SumiCanvas {
        id: canvas
        anchors.top: topBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        // the pane: the sidebar's own padding is the gap on its side, paneMargin elsewhere
        anchors.leftMargin: !window.framed ? 0 : window.sidebarOnLeft ? Tokens.sidebarWidth : Tokens.paneMargin
        anchors.rightMargin: !window.framed ? 0 : window.sidebarOnLeft ? Tokens.paneMargin : Tokens.sidebarWidth
        // framed, the pane goes under the home indicator like the library's: only what is on it keeps clear
        anchors.bottomMargin: window.framed ? Tokens.paneMargin : safeArea.marginBottom
        canvasDark: Tokens.canvasDark
        canvasLight: Tokens.canvasLight
        collapseButton: Tokens.collapseButton
        collapseButtonIcon: Tokens.collapseButtonIcon
        onNotice: text => snackbar.show(text)
        // the core's confirmations and errors; it waits for the answer unless id is 0
        onMessageBoxRequested: (id, type, title, message, buttons) => messageDialog.show(id, type, title, message, buttons)
        // closing the last tab goes back to the library, as the core's closeTab() does with its own
        property int lastTabCount: 0
        onUiChanged: {
            if (ready && lastTabCount > 0 && tabs.length === 0)
                window.homeShown = true
            lastTabCount = tabs.length
        }
        // the outline and layers are listed only while a sidebar shows them
        listsWanted: window.sidebarOpen
        // "tabs" shows the outline while the tab bar is on (Sidebar.shownView)
        outlineWanted: window.sidebarOpen && (window.sidebarView === "outline"
            || (window.sidebarView === "tabs" && editorTabBar))
        onReadyChanged: if (ready) {
            canvas.inputDiagnostics = canvas.inputDiagnostics || canvas.configInt("inputDiagnostics", 0) !== 0
            canvas.haptics = canvas.configInt("haptics", 1) !== 0
            canvas.scanFeedback = canvas.configInt("scanFeedback", 0) !== 0
            window.loadSidebarState()
            window.homeShown = canvas.tabs.length === 0
                || (!canvas.commandLineDocument && canvas.configInt("reopenLastDoc", 1) === 0)
        }

        // the panes the core draws into, one or two (split view)
        SplitPanes {
            id: splitPanes
            anchors.fill: parent
            canvas: canvas
            outerCorner: window.framed ? Tokens.paneCorner : 0
            avoidRect: navigationBar.visible
                ? Qt.rect(navigationBar.x, navigationBar.y, navigationBar.width, navigationBar.height) : Qt.rect(0, 0, 0, 0)
            onOpenDocumentRequested: window.homeShown = true
        }
    }

    PaneCorners {
        anchors.fill: canvas
        visible: window.framed
        radius: Tokens.paneCorner
        color: window.color
    }

    // the floating UI, in the canvas's coordinates (the selection popup's position is the canvas's)
    Item {
        id: overCanvas
        anchors.fill: canvas
        visible: canvas.ready

        // the room the centred tool bar has between the page toolbars, from their button counts (static: a
        //  pressed button's spring must not collapse a tool).  Wide: toolbarRowGap clear of both; on a phone
        //  the three toolbars are joined and the tool bar fills the room exactly
        readonly property real sideToolbarWidth: window.compact ? Tokens.toolbarWidthFor(1)
            : Math.max(Tokens.toolbarWidthFor(2), Tokens.toolbarWidthFor(4))
        readonly property real toolRowRoom: width - 2 * (window.toolbarEdge + sideToolbarWidth
            + (window.compact ? Tokens.segmentGap : Tokens.toolbarRowGap))

        // page tools: the sidebar, paste (on a phone paste is in the page actions menu)
        ToolbarSegment {
            id: pageToolbar
            anchors.left: parent.left
            anchors.leftMargin: window.toolbarEdge
            y: Tokens.toolbarTopMargin
            joinRight: window.compact
            joinBottom: false
            BarButton {
                id: sidebarButton
                // names the side the sidebar opens on (docs/agent/sidebar.md)
                icon: window.sidebarOnLeft ? "ic_menu_sidebar_left" : "ic_menu_sidebar_right"
                selected: window.sidebarOpen
                tooltip: sidebarAction.tooltip
                shortcut: sidebarAction.shortcut
                onClicked: window.toggleSidebar()
                CoreAction { id: sidebarAction; canvas: canvas; name: "actionShow_Sidebar" }
            }
            BarButton {
                visible: !window.compact
                icon: "ic_menu_paste"
                tooltip: pasteAction.tooltip
                shortcut: pasteAction.shortcut
                enabled: pasteAction.enabled
                onClicked: pasteAction.trigger()
                CoreAction { id: pasteAction; canvas: canvas; name: "actionPaste" }
            }
        }

        FloatingToolbar {
            id: floatingToolbar
            canvas: canvas
            anchors.horizontalCenter: parent.horizontalCenter
            y: Tokens.toolbarTopMargin
            compact: window.compact
            covered: window.homeShown
            availableWidth: overCanvas.toolRowRoom
            fillWidth: window.compact ? overCanvas.toolRowRoom : 0
            compactUndoAnchor: navigationBar.undoButton
            externalHistoryPanel: navigationHistoryPanel
            onSettingsRequested: pageId => window.openSettings(pageId)
        }

        // adding and keeping: tags, Add Page, the "+" menu, Save; on a phone one button opening them as a menu
        //  (with Paste), joined to the tool bar
        ToolbarSegment {
            id: addingToolbar
            anchors.right: parent.right
            anchors.rightMargin: window.toolbarEdge
            y: Tokens.toolbarTopMargin
            joinLeft: window.compact
            BarButton {
                id: pageActionsButton
                visible: window.compact
                icon: "ic_menu_overflow"
                tooltip: qsTr("Page actions")
                selected: pageActionsMenu.visible || menus.addPage.visible || menus.insert.visible || pageTagMenu.visible
                onClicked: {
                    if (pageActionsMenu.visible)
                        pageActionsMenu.close()
                    else
                        pageActionsMenu.openBelow(addingToolbar, true, Tokens.toolbarMenuGap)
                }
            }
            BarButton {
                visible: !window.compact
                icon: "ic_tag"
                selected: pageTagMenu.visible
                tooltip: canvas.translate("Tag this page or notebook")
                onClicked: {
                    if (pageTagMenu.visible) {
                        pageTagMenu.close()
                        return
                    }
                    // pressed again while tags ride on the pointer: they go, and it starts over (TagMenu)
                    canvas.cancelTagPlacement()
                    pageTagMenu.openBelow(addingToolbar, true, Tokens.toolbarMenuGap)
                }
            }
            BarButton {
                id: addPageButton
                visible: !window.compact
                icon: "ic_menu_file_plus"
                selected: menus.addPage.visible
                tooltip: canvas.translate("Add Page")
                onClicked: menus.toggleBelowToolbar(menus.addPage, addingToolbar)
            }
            BarButton {
                id: insertButton
                visible: !window.compact
                icon: "ic_menu_plus"
                selected: menus.insert.visible
                tooltip: canvas.translate("Add paper, a patch, a document or a photo to this page")
                onClicked: menus.toggleBelowToolbar(menus.insert, addingToolbar)
            }
            BarButton {
                visible: !window.compact
                icon: "ic_menu_save"
                tooltip: saveAction.tooltip
                shortcut: saveAction.shortcut
                enabled: saveAction.enabled
                onClicked: saveAction.trigger()
                CoreAction { id: saveAction; canvas: canvas; name: "actionSave" }
            }
        }
        // the phone's page actions: the wide row's Paste and adding toolbar as one menu; each opens what its
        //  button opens, under the toolbar row
        MenuPopup {
            id: pageActionsMenu
            canvas: canvas
            groups: [
                [ { text: canvas.translate("Tag this page or notebook"), icon: "ic_tag", onTriggered: () => {
                      canvas.cancelTagPlacement()
                      pageTagMenu.openBelow(addingToolbar, true, Tokens.toolbarMenuGap)
                  } },
                  { text: canvas.translate("Add Page"), icon: "ic_menu_file_plus",
                    onTriggered: () => menus.addPage.openBelow(addingToolbar, true, Tokens.toolbarMenuGap) },
                  { text: canvas.translate("Insert"), icon: "ic_menu_plus",
                    onTriggered: () => menus.insert.openBelow(addingToolbar, true, Tokens.toolbarMenuGap) } ],
                [ { action: "actionPaste", icon: "ic_menu_paste" },
                  { action: "actionSave", icon: "ic_menu_save" } ]
            ]
        }

        // "Place your tag" while tags ride on the pointer (MainWindow::syncTagPlaceHint), centred under the
        //  toolbar row, with an X that drops them - the touch equivalent of Escape
        ToolbarSegment {
            id: tagPlaceHint
            visible: canvas.pendingTagCount > 0
            anchors.horizontalCenter: parent.horizontalCenter
            // below the tools and their quick settings, which are centred like it
            y: floatingToolbar.y + floatingToolbar.height + Tokens.toolbarTopMargin
            Text {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: Tokens.tagHintPaddingH - Tokens.toolbarPaddingH
                // a phone: two lines rather than past the screen's edges
                width: Math.min(implicitWidth, overCanvas.width - 2 * window.toolbarEdge
                    - Tokens.toolbarWidthFor(1) - Tokens.buttonSpacing)
                wrapMode: Text.WordWrap
                text: canvas.pendingTagCount > 1 ? qsTr("Place your tags: tap where they go, or drag them there")
                    : qsTr("Place your tag: tap where it goes, or drag it there")
                color: Tokens.iconOnToolbar
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.bodyMediumSize
            }
            BarButton {
                icon: "ic_menu_cancel"
                tooltip: canvas.translate("Cancel")
                onClicked: canvas.cancelTagPlacement()
            }
        }

        SelectionBar {
            canvas: canvas
            paneHere: canvas.activePane < 2
        }

        RegionPanel {
            id: regionPanel
            canvas: canvas
            paneHere: canvas.activePane < 2
        }

        // the uneven Paper Patch's line marks, on the patch's edge while the panel's Mark Lines is on
        RegionLineMarks {
            canvas: canvas
            active: regionPanel.marking
        }

        // floating: closes on a press anywhere else over the canvas, which still goes on to the canvas (as in
        //  ugui).  Not on the sidebar button: that press closing it first made the button's click open it again.
        //  This area sees presses Qt delivers (the mouse, and a pen or finger on a QML control); pressThrough
        //  keeps it out of SumiCanvas::paneAt, so a pen or finger over the canvas goes straight to the pane and
        //  closes the sidebar through canvasPressed below.  Closed after the press is delivered: disabling the
        //  area while Qt is still handing the press on is not something to rely on
        MouseArea {
            readonly property bool pressThrough: true
            anchors.fill: parent
            enabled: window.sidebarOpen && !window.sidebarPinned && !window.compact
            onPressed: mouse => {
                const onButton = sidebarButton.contains(sidebarButton.mapFromItem(this, mouse.x, mouse.y))
                if (!onButton)
                    Qt.callLater(window.closeFloatingSidebar)
                mouse.accepted = false
            }
        }
        Connections {
            target: canvas
            function onCanvasPressed() { window.closeFloatingSidebar() }
        }
        Sidebar {
            id: floatingSidebar
            visible: window.sidebarOpen && !window.sidebarPinned && !window.compact
            readonly property real topInset: Tokens.toolbarTopMargin + Tokens.toolbarHeight + Tokens.sidebarFloatingGap
            y: topInset
            // ends above the navigation bar where the two would overlap (on the left, or in a narrow window)
            readonly property bool overNavigation: navigationBar.visible
                && x < navigationBar.x + navigationBar.width && x + width > navigationBar.x
            height: (overNavigation ? navigationBar.y - Tokens.sidebarFloatingGap : parent.height - Tokens.toolbarMargin)
                - topInset
            width: Tokens.sidebarWidth
            x: window.sidebarOnLeft ? Tokens.toolbarMargin : parent.width - width - Tokens.toolbarMargin
            canvas: canvas
            textDialog: textDialog
            pagesController: pagesController
            pinned: false
            onLeft: window.sidebarOnLeft
            view: window.sidebarView
            onViewPicked: picked => window.sidebarView = picked
            onPinToggled: window.sidebarPinned = true
            onLibraryRequested: { window.homeShown = true; window.sidebarOpen = false }
            onSideToggled: window.sidebarOnLeft = !window.sidebarOnLeft
            onCloseClicked: window.sidebarOpen = false
            onNavigated: window.sidebarOpen = false
        }

        // back/forward, the page stepper and the zoom (the ugui status bar), bottom left; the floating
        //  sidebar ends above it
        //  On a phone it is centred, with Undo / Redo first and their History panel stacked above it
        NavigationBar {
            id: navigationBar
            canvas: canvas
            compact: window.compact
            historyPanel: window.compact ? navigationHistoryPanel : null
            availableWidth: parent.width - 2 * window.toolbarEdge
            x: window.compact ? Math.round((parent.width - width) / 2) : Tokens.toolbarMargin
            // minimal space below (Tokens.navigationBarBottomMargin): edge to edge the home indicator's safe
            //  area below the canvas counts toward it; framed, it is measured inside the pane, clear of the indicator
            y: parent.height - height - (window.framed
                ? Math.max(Tokens.navigationBarBottomMargin, safeArea.marginBottom - Tokens.paneMargin)
                : Math.max(0, Tokens.navigationBarBottomMargin - safeArea.marginBottom))
        }
        HistoryPanel {
            id: navigationHistoryPanel
            canvas: canvas
            minimumWidth: navigationBar.width
            x: navigationBar.x + (navigationBar.width - width) / 2
            y: navigationBar.y - height - Tokens.segmentGap
        }

        // the Pages view's select bar: over the canvas beside the sidebar's panel (it is wider than the
        //  panel), at the bottom; it stays above the navigation bar where the two would overlap
        PageSelectBar {
            id: pageSelectBar
            controller: pagesController
            visible: pagesController.active && window.sidebarOpen && window.sidebarView === "pages" && !window.homeShown
            readonly property real panelEdge: window.sidebarPinned ? Tokens.toolbarMargin
                : Tokens.toolbarMargin + Tokens.sidebarWidth + Tokens.sidebarFloatingGap
            x: window.sidebarOnLeft ? panelEdge : parent.width - width - panelEdge
            readonly property bool overNavigation: navigationBar.visible && x < navigationBar.x + navigationBar.width
            y: parent.height - height - Tokens.toolbarMargin
                - (overNavigation ? navigationBar.height + Tokens.sidebarFloatingGap : 0)
        }

        // the shape bar while a polyline or curve is being placed: docked at the bottom, centred over the
        //  canvas; lifted above the navigation bar (and on a phone its History panel) where they would meet -
        //  always on a phone, where that bar is centred too
        ShapeBar {
            id: shapeBar
            canvas: canvas
            visible: active && !window.homeShown
            availableWidth: parent.width - 2 * window.toolbarEdge
            x: Math.round((parent.width - width) / 2)
            readonly property bool overNavigation: navigationBar.visible
                && x < navigationBar.x + navigationBar.width && x + width > navigationBar.x
            readonly property real navigationTop: navigationHistoryPanel.visible ? navigationHistoryPanel.y : navigationBar.y
            y: overNavigation ? navigationTop - height - Tokens.shapeBarAboveNavigation
                : parent.height - height - window.toolbarEdge
        }

        // the one hover tooltip every button reports to (Tooltips.qml); it moves itself into the overlay
        PlainTooltip {}

        Snackbar {
            id: snackbar
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            // above the Pages view's select bar while it shows, which it would cover
            anchors.bottomMargin: Math.max(Tokens.snackbarMargin
                + (pageSelectBar.visible ? pageSelectBar.height + Tokens.sidebarFloatingGap : 0)
                // a phone: the centred navigation bar is under it
                + (window.compact && navigationBar.visible ? navigationBar.height + Tokens.snackbarAboveBar : 0),
                // and above the shape bar, centred like it
                shapeBar.visible ? parent.height - shapeBar.y + Tokens.snackbarAboveBar : 0)
        }
    }

    // a phone's sidebar: a modal drawer over the editor, from the side the sidebar is on, never pinned.  It
    //  follows sidebarOpen (sidebarDrawerWanted); a tap on the scrim, a swipe, Close, or going to a place in it
    //  (an outline entry, a page, a tab, the library) closes it
    ModalDrawer {
        id: sidebarDrawer
        edge: window.sidebarOnLeft ? Qt.LeftEdge : Qt.RightEdge
        insetTop: safeArea.marginTop
        insetBottom: safeArea.marginBottom
        insetSide: window.sidebarOnLeft ? safeArea.marginLeft : safeArea.marginRight
        onClosed: if (window.compact) window.sidebarOpen = false
        Sidebar {
            anchors.fill: parent
            canvas: canvas
            textDialog: textDialog
            pagesController: pagesController
            pinned: true          // no panel of its own: the drawer is its surface
            pinnable: false
            onLeft: window.sidebarOnLeft
            view: window.sidebarView
            onViewPicked: picked => window.sidebarView = picked
            onLibraryRequested: { window.homeShown = true; window.sidebarOpen = false }
            onSideToggled: window.sidebarOnLeft = !window.sidebarOnLeft
            onCloseClicked: window.sidebarOpen = false
            onNavigated: window.sidebarOpen = false
        }
    }

    HomeScreen {
        id: homeScreen
        visible: window.homeShown
        anchors.top: topBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        // down to the window's edge: it keeps its own controls clear of the home indicator, and the editor's
        //  bars behind it would show below it otherwise
        anchors.bottom: parent.bottom
        canvas: canvas
        textDialog: textDialog
        confirmDialog: confirmDialog
        compact: window.compact
        safeInsetTop: safeArea.marginTop
        safeInsetBottom: safeArea.marginBottom
        safeInsetLeft: safeArea.marginLeft
        onDocumentOpened: window.homeShown = false
        onSettingsClicked: window.openSettings()
        onNotice: text => snackbar.show(text)
    }

    function toggleSidebar() { sidebarOpen = !sidebarOpen }
    // a press elsewhere over the canvas: a floating sidebar gets out of the way, a pinned one stays
    function closeFloatingSidebar() {
        if (!sidebarPinned)
            sidebarOpen = false
    }

    TextDialog { id: textDialog }
    ConfirmDialog { id: confirmDialog }
    // Screenshot and Edit Image: opens itself when the core asks for it (canvas.cropKind)
    CropDialog { canvas: canvas }
    // Scan Document: opens itself when the core has a scan session (canvas.scanStep), the camera over it
    //  when the core opens a camera (canvas.cameraOpen)
    ScanDialog { canvas: canvas }
    CameraDialog { canvas: canvas }
    // Page Setup, Change Margin, Theme, the whiteboard dialogs: open themselves when the core asks
    //  (canvas.dialogKind)
    HostDialogs {
        id: hostDialogs
        canvas: canvas
        onWhiteboardOpened: window.homeShown = false
        onLibraryRequested: window.homeShown = true
    }
    MessageDialog {
        id: messageDialog
        onAnswered: (id, buttonIndex) => { if (id !== 0) canvas.answerMessageBox(id, buttonIndex) }
    }
    // the selection bar's Create Link: opens itself when the core asks for it (canvas.linkRevision)
    LinkDialog { canvas: canvas }
    // every file the core asks for (Save As, exports, Insert Document / Image)
    CoreFilePicker { canvas: canvas }
    // the core's busy box while it imports a PDF or a Noteful notebook on the UI thread
    ProgressDialog { canvas: canvas }
    // which page of a several-page PDF or document Insert PDF / Insert Document takes
    PageNumberDialog { canvas: canvas }

    // files dropped on the window (the ugui app's SDL_DROPFILE).  The editor: ScribbleApp::dropFile, the same
    //  code (a document opens in a tab, an image is inserted, a foreign SVG pasted where it was dropped).  The
    //  home screen: the import FAB's path - into the library, then opened
    function dropUrls(urls, x, y) {
        for (const url of urls) {
            if (window.homeShown) {
                const name = url.toString().toLowerCase()
                const kind = name.endsWith(".pdf") ? "pdf"
                    : name.endsWith(".noteful") || name.endsWith(".zip") ? "noteful" : "document"
                const docPath = canvas.importFile(kind, url)
                if (docPath !== "" && canvas.openDocument(docPath))
                    window.homeShown = false
            }
            else {
                const point = canvas.mapFromItem(null, x, y)
                canvas.dropFile(url, point.x, point.y)
            }
        }
    }
    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: drop => {
            if (!drop.hasUrls || !canvas.ready)
                return
            window.dropUrls(drop.urls, drop.x, drop.y)
            drop.acceptProposedAction()
        }
    }

    // the core's Preferences dialog is ugui's; the Qt UI has its own (Ctrl+P, the overflow menu)
    SettingsDialog {
        id: settingsDialog
        canvas: canvas
        textDialog: textDialog
        confirmDialog: confirmDialog
    }
    function openSettings(pageId) { settingsDialog.openSettings(pageId) }

    EditorMenus {
        id: menus
        canvas: canvas
        hostWindow: window
        layoutEditor: hostDialogs.pageSetup
    }

    PageTagMenu {
        id: pageTagMenu
        canvas: canvas
    }

    // the active tab tapped again (ugui's MainWindow::onTab): Rename, Manage Tags
    MenuPopup {
        id: tabMenu
        canvas: canvas
        property int tabIndex: -1
        property Item chip: null
        readonly property string tabTitle: tabIndex >= 0 && tabIndex < canvas.tabs.length ? canvas.tabs[tabIndex] : ""
        groups: [[
            { text: qsTr("Rename"), icon: "ic_menu_editbox", onTriggered: () => {
                const index = tabMenu.tabIndex
                textDialog.ask(qsTr("Rename Document"), tabMenu.tabTitle, qsTr("Rename"), name => canvas.renameTab(index, name))
            } },
            { text: qsTr("Manage Tags…"), icon: "ic_tag", onTriggered: () => notebookTagsMenu.openBelow(tabMenu.chip, false) },
            { text: qsTr("Open in New Window"), icon: "ic_menu_split_lr", enabled: canvas.documentWindowsAvailable,
              onTriggered: () => window.openInNewWindow(tabMenu.tabIndex) }
        ]]
    }

    // --- document windows (DocumentWindow.qml, docs/agent/qt-spike.md "Multiple windows")
    function openInNewWindow(tab) {
        if (!canvas.openDocumentWindow(tab))
            snackbar.show(qsTr("No more windows can be opened"))
    }
    // the windows made, kept here so the garbage collector leaves them alone (a Window made with no parent
    //  belongs to JavaScript); each leaves the list as it is destroyed
    property var documentWindows: []
    Component {
        id: documentWindowComponent
        DocumentWindow {}
    }
    Connections {
        target: canvas
        function onDocumentWindowRequested(slot, scene) {
            const made = documentWindowComponent.createObject(null, { canvas: canvas, slot: slot, scene: scene })
            if (!made)
                return
            window.documentWindows.push(made)
            made.Component.destruction.connect(() => {
                window.documentWindows = window.documentWindows.filter(other => other !== made)
            })
        }
    }
    // the active document in a window of its own (ugui has none; iPadOS's own New Window comes as a scene)
    Shortcut {
        sequence: "Ctrl+Shift+N"
        enabled: canvas.ready && canvas.documentWindowsAvailable && canvas.activeTab >= 0 && !window.homeShown
            && !window.coreShortcuts.some(entry => entry.key === "Ctrl+Shift+N")
        onActivated: window.openInNewWindow(canvas.activeTab)
    }
    // Recent Documents (ugui's title button menu, MainWindow::menuRecent_Files): the core's recent list,
    //  newest first, without the open document and files that are gone; a pick opens it as the ugui menu
    //  did (ScribbleApp::openRecentFile: saves the current document first) and leaves the home screen
    MenuPopup {
        id: recentMenu
        canvas: canvas
        function openFor(button) {
            const paths = canvas.recentDocuments()
            const entries = paths.length === 0
                ? [{ text: qsTr("No recent documents"), enabled: false }]
                : paths.map(path => ({
                    text: path.replace(/^.*[\\/]/, "").replace(/\.[^.]*$/, ""),
                    icon: "ic_menu_document",
                    onTriggered: () => { if (canvas.openRecentDocument(path)) window.homeShown = false }
                }))
            groups = [entries]
            openBelow(button, false, Tokens.menuOffset)
        }
    }
    // the open notebook's tags in the tag menu (the toolbar tag button's Whole Notebook list, opened on it
    // directly): each tick is saved into the document at once and the menu stays open
    TagMenu {
        id: notebookTagsMenu
        canvas: canvas
        label: qsTr("Tag notebook")
        onAboutToShow: checkedIds = canvas.notebookTags()
        onToggled: canvas.setNotebookTags(checkedIds)
    }
    // Escape drops tags riding on the pointer (ScribbleApp::keyPressEvent): a hovering pointer never presses
    //  the canvas, so nothing else would see it.  Not while a menu is up: its own Escape closes it
    Shortcut {
        sequence: "Escape"
        enabled: canvas.pendingTagCount > 0 && !pageTagMenu.visible && !window.homeShown
        onActivated: canvas.cancelTagPlacement()
    }
    // Escape leaves the Pages view's select mode
    Shortcut {
        sequence: "Escape"
        enabled: pagesController.active && canvas.pendingTagCount === 0 && !window.homeShown
        onActivated: pagesController.exit()
    }

    // --- keyboard: the core's own shortcuts (MainWindow::shortcuts), since it sees no keys.  The few whose
    //  action needs the SDL window it does not have run the Qt window's version instead.
    readonly property var shortcutOverrides: ({
        actionFullscreen: () => menus.toggleFullscreen(),
        actionExit: () => window.close(),
        actionShow_Sidebar: () => window.toggleSidebar(),
        actionPreferences: () => window.openSettings()
    })
    readonly property var coreShortcuts: canvas.ready ? canvas.shortcuts() : []
    Instantiator {
        model: window.coreShortcuts
        delegate: Shortcut {
            required property var modelData
            // the home screen takes only the window's own (full screen, quit, settings)
            enabled: !window.homeShown || window.shortcutOverrides[modelData.action] !== undefined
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

    // Settings > Advanced > Input diagnostics: over everything, popups included, and never in the way of input
    InputDiagnostics {
        canvas: canvas
        z: 2000000
        anchors.right: parent.right
        anchors.top: topBar.bottom
        anchors.rightMargin: Tokens.diagnosticsMargin + safeArea.marginRight
        anchors.topMargin: Tokens.diagnosticsMargin
    }
}

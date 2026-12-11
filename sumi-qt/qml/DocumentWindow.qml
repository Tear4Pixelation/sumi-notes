import QtQml
import QtQuick
import QtQuick.Window
import Sumi

// A document window (docs/agent/qt-spike.md "Multiple windows"): one tab's document in a window of its own,
//  beside the main window - two notebooks side by side on the desktop, or in two iPad windows (iPadOS
//  windowing, Split View, Stage Manager).  The core keeps it as an area of its own (pane 2 + slot) over the
//  one shared core: the same document in two windows is one ScribbleDoc, as in a split, so it is saved once
//  and an edit in one window shows in the other.  The tools, the pen and the history are the app's: the
//  toolbar here is the main window's, acting on whichever pane is active, and a press or the keyboard
//  focus in this window makes its pane the active one (SumiCanvas::activateWindowPane).
// Main.qml makes it on SumiCanvas.documentWindowRequested; closing it gives the document back to its tab
//  (saved, unless another pane shows it).  The core closing its slot (the tab closed, the document reset to
//  untitled) closes the window.
Window {
    id: documentWindow

    required property SumiCanvas canvas
    required property int slot
    // iOS: the scene the system made for this window (iosplatform.mm), empty on desktop
    property string scene: ""

    readonly property bool mobile: Qt.platform.os === "ios" || Qt.platform.os === "android"
    width: 900
    height: 760
    visibility: mobile ? Window.Maximized : Window.AutomaticVisibility
    flags: mobile ? (Qt.Window | Qt.ExpandedClientAreaHint) : Qt.Window
    color: Tokens.canvas

    // the tab shown (SumiCanvas.windowTabs): -2 once the core has closed the slot
    readonly property int tab: canvas.ready && slot >= 0 && slot < canvas.windowTabs.length ? canvas.windowTabs[slot] : -2
    readonly property string documentTitle: tab >= 0 && tab < canvas.tabs.length ? canvas.tabs[tab] : ""
    title: documentTitle !== "" ? documentTitle + " - " + qsTr("Sumi") : qsTr("Sumi")
    readonly property bool active: canvas.activePane === 2 + slot
    readonly property bool compact: width < Tokens.compactWidthMax
    readonly property real toolbarEdge: compact ? Tokens.compactToolbarMargin : Tokens.toolbarMargin
    property bool closingDone: false

    onTabChanged: {
        if (tab === -2 && visible && !closingDone)
            Qt.callLater(documentWindow.close)
    }
    onClosing: {
        closingDone = true
        canvas.closeDocumentWindow(documentWindow, slot)
        Qt.callLater(documentWindow.destroy)
    }
    Connections {
        target: documentWindow.canvas
        function onCloseDocumentWindows() { documentWindow.close() }
    }

    Item {
        id: safeArea
        anchors.fill: parent
        readonly property real marginTop: SafeArea.margins.top
        readonly property real marginLeft: SafeArea.margins.left
        readonly property real marginBottom: SafeArea.margins.bottom
    }

    SumiPane {
        id: pane
        canvas: documentWindow.canvas
        pane: 2 + documentWindow.slot
        anchors.fill: parent
        anchors.bottomMargin: safeArea.marginBottom
    }
    ScrollerOverlay {
        pane: pane
        canvas: documentWindow.canvas
        anchors.fill: pane
    }

    Item {
        id: overCanvas
        anchors.fill: pane
        visible: documentWindow.canvas.ready

        // which document this is: the window's title on an iPad has no title bar to show it
        ToolbarSegment {
            id: titleSegment
            anchors.left: parent.left
            anchors.leftMargin: documentWindow.toolbarEdge + safeArea.marginLeft
                + documentWindow.canvas.windowControlsLeadingFor(documentWindow)
            y: Tokens.toolbarTopMargin + safeArea.marginTop
            visible: documentWindow.documentTitle !== "" && !documentWindow.compact
            Text {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: Tokens.tagHintPaddingH - Tokens.toolbarPaddingH
                rightPadding: leftPadding
                width: Math.min(implicitWidth, Tokens.sidebarWidth)
                elide: Text.ElideRight
                text: documentWindow.documentTitle
                color: Tokens.iconOnToolbar
                font.family: Tokens.fontFamily
                font.pixelSize: Tokens.labelLargeSize
                font.weight: Tokens.labelLargeWeight
            }
        }

        FloatingToolbar {
            id: floatingToolbar
            canvas: documentWindow.canvas
            anchors.horizontalCenter: parent.horizontalCenter
            y: Tokens.toolbarTopMargin + safeArea.marginTop
            compact: documentWindow.compact
            availableWidth: parent.width - 2 * (documentWindow.toolbarEdge + titleSegment.width + Tokens.toolbarRowGap)
        }

        SelectionBar {
            canvas: documentWindow.canvas
            bounds: overCanvas
            paneHere: documentWindow.active
        }

        PlainTooltip {}
    }

    // the core's shortcuts, as in the main window; the ones that act on the main window's own UI stay there
    readonly property var mainWindowActions: ["actionShow_Sidebar", "actionPreferences", "actionFullscreen",
        "actionSplitView", "actionSplitH12", "actionSplitH21", "actionSplitV12", "actionSplitV21"]
    readonly property var coreShortcuts: canvas.ready ? canvas.shortcuts() : []
    Instantiator {
        model: documentWindow.coreShortcuts
        delegate: Shortcut {
            required property var modelData
            enabled: !documentWindow.mainWindowActions.includes(modelData.action)
            sequence: modelData.key
            onActivated: {
                // Exit closes this window only; the app quits from the main window
                if (modelData.action === "actionExit")
                    documentWindow.close()
                else
                    documentWindow.canvas.trigger(modelData.action)
            }
        }
    }
    Shortcut {
        enabled: !documentWindow.coreShortcuts.some(entry => entry.key === "Ctrl+Shift+Z")
        sequence: "Ctrl+Shift+Z"
        onActivated: documentWindow.canvas.trigger("actionRedo")
    }
    Shortcut {
        sequence: "Ctrl+Shift+W"
        onActivated: documentWindow.close()
    }

    Component.onCompleted: {
        // before the first frame: the shared GL context, and the scene on iOS
        canvas.attachWindow(documentWindow, slot)
        if (scene !== "")
            canvas.placeWindowInScene(documentWindow, scene)
        visible = true
        requestActivate()
    }
}

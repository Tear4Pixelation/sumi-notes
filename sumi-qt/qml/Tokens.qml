pragma Singleton
import QtQuick
import Sumi

// The Qt UI's design tokens.  Colors are Material 3 roles only, generated from a seed by MaterialColors
//  (Google's 2025 color spec, materialroles.h); a component token here names the role it takes, never a
//  hex value.  Which role is androidx Compose Material3's token for that component; where one differs, the
//  comment says why (all of them: docs/agent/material-colors.md, "Component mapping").
// Shapes, sizes and motion are Hiki's floating toolbar (Hiki: hiki/docs/ui-formatting-bar.md,
//  editor/FormattingBar.kt): M3 Expressive floating toolbars, 48 high instead of 64, joined like
//  segmented buttons where they meet.
QtObject {
    // Hiki's two color styles for toolbars and menus: vibrant and standard (default: user 2026-12-08, the
    //  toolbars a plain surface like the tab row, not tertiary)
    property bool vibrant: false

    // --- color roles: toolbar and its menus share one style (Hiki, user decision 2026-11-14) ---
    readonly property color toolbarContainer: vibrant ? MaterialColors.tertiaryContainer : MaterialColors.surfaceContainerHighest
    readonly property color iconOnToolbar: vibrant ? MaterialColors.onTertiaryContainer : MaterialColors.onSurfaceVariant  // content and state layer
    // one accent family (user 2026-12-08): primary for the active tool; primaryContainer for "where you are"
    //  (active tab, home while home shows, the current sidebar row and settings category); secondaryContainer
    //  only for neutral tonal parts (tag chips, unselected choices, slider tracks); tertiary only for search hits
    readonly property color currentContainer: MaterialColors.primaryContainer
    readonly property color textOnCurrent: MaterialColors.onPrimaryContainer
    readonly property color selectedContainer: vibrant ? MaterialColors.tertiary : MaterialColors.primary  // the active item (user 2026-12-08)
    readonly property color iconOnSelected: vibrant ? MaterialColors.onTertiary : MaterialColors.onPrimary
    readonly property color swatchOutline: MaterialColors.outlineVariant
    // between groups of one toolbar (the quick settings): the divider role
    readonly property color toolbarDivider: vibrant ? MaterialColors.onTertiaryContainer : MaterialColors.outlineVariant
    // around the pages: the dimmest surface - the same as surface (Scaffold's container) in dark, but in light
    //  dark enough for white paper to stand out (1.40:1; surface 1.05).  The core draws it too
    //  (SumiCanvas.canvasDark/Light, bound in Main.qml): both schemes', since Invert Colors shows the dark one
    //  in the light theme as well
    readonly property color canvasDark: MaterialColors.surfaceDimOfDark
    readonly property color canvasLight: MaterialColors.surfaceDimOfLight
    readonly property color canvas: MaterialColors.dark ? canvasDark : canvasLight
    // the expand button the core draws on a page with a hidden end: as the floating toolbars
    readonly property color collapseButton: toolbarContainer
    readonly property color collapseButtonIcon: iconOnToolbar
    // menus (Hiki's HikiMenuDefaults.colors): the toolbar's container; standard style dims the icons
    readonly property color menuText: vibrant ? MaterialColors.onTertiaryContainer : MaterialColors.onSurface
    readonly property color menuIcon: vibrant ? MaterialColors.onTertiaryContainer : MaterialColors.onSurfaceVariant
    readonly property color menuDanger: MaterialColors.error
    // top app bar (holds the tabs): lifted off the canvas (user, 2026-12-22; a bar darker than it "didn't seem
    //  quite right"), as M3's app bar with content under it, and one surface with the pinned sidebar's frame
    readonly property color topBarContainer: windowFrame
    readonly property color iconOnTopBar: MaterialColors.onSurfaceVariant         // trailing icons
    readonly property color leadingIconOnTopBar: MaterialColors.onSurface         // Home
    // tabs are joined surfaces like the toolbars: the open ones quiet, the active one in the toolbar's color
    readonly property color tabContainer: MaterialColors.surfaceContainerHighest
    readonly property color tabText: MaterialColors.onSurfaceVariant
    readonly property color activeTabContainer: currentContainer
    readonly property color textOnActiveTab: textOnCurrent
    // sidebar (Hiki's sidebar, hiki/docs/ui-sidebar.md).  Pinned it is Hiki's frame: the window surface
    //  around the sidebar and the bar, the canvas a rounded pane; floating, an elevated panel over the canvas.
    readonly property color windowFrame: MaterialColors.surfaceContainer
    readonly property color floatingSidebar: MaterialColors.surfaceContainer
    readonly property color rowText: MaterialColors.onSurface
    readonly property color rowSubtle: MaterialColors.onSurfaceVariant      // page numbers, trailing icons
    readonly property color rowSelected: currentContainer  // the current entry or layer
    readonly property color textOnRowSelected: textOnCurrent
    // dragging a row onto another (the outline nests it there): a selected list item's container, a tone apart
    //  from the current row's
    readonly property color rowDropTarget: MaterialColors.secondaryContainer
    // the sidebar's search field (a stadium under the section header, as ugui's search row)
    readonly property color sidebarSearchField: MaterialColors.surfaceContainerHigh
    readonly property color sectionHeaderText: MaterialColors.onSurfaceVariant
    // dialogs (M3 basic dialog)
    readonly property color dialogContainer: MaterialColors.surfaceContainerHigh
    readonly property color dialogTitle: MaterialColors.onSurface
    readonly property color dialogText: MaterialColors.onSurfaceVariant
    readonly property color dialogAction: MaterialColors.primary
    readonly property color fieldOutline: MaterialColors.outline
    readonly property color fieldOutlineFocused: MaterialColors.primary
    // every text field: the caret, and the selection behind text that keeps its color (TextSelectionColors)
    readonly property color textCaret: MaterialColors.primary
    readonly property color textCaretError: MaterialColors.error
    readonly property color textSelection: Qt.alpha(MaterialColors.primary, 0.4)
    readonly property color searchFieldIcon: MaterialColors.onSurface   // a search field's leading icon
    // disabled content (at disabledContentOpacity) is onSurface whatever it is enabled, a text button's label
    //  onSurfaceVariant; a disabled button's container is onSurface at disabledContainerOpacity
    readonly property color disabledContent: MaterialColors.onSurface
    readonly property color disabledButtonLabel: MaterialColors.onSurfaceVariant
    readonly property color scrim: Qt.alpha(MaterialColors.scrim, 0.32)
    // settings (Hiki's Settings dialog, hiki/docs/ui-settings.md): the dialog is the window surface, its
    //  categories a connected list on it, the page a pane (a dialog's container) with connected lists of rows
    //  (list items: surface)
    readonly property color settingsContainer: MaterialColors.surfaceContainer
    readonly property color settingsTitle: MaterialColors.onSurface
    readonly property color settingsText: MaterialColors.onSurface
    readonly property color settingsSubtle: MaterialColors.onSurfaceVariant      // supporting text, headers
    readonly property color settingsCategory: MaterialColors.surface        // a category item at rest
    readonly property color settingsCategorySelected: currentContainer
    readonly property color textOnSettingsCategorySelected: textOnCurrent
    readonly property color settingsSearchField: MaterialColors.surfaceContainerHigh
    readonly property color settingsPane: MaterialColors.surfaceContainerHigh
    readonly property color settingsItem: MaterialColors.surface
    readonly property color settingsMatch: MaterialColors.tertiaryContainer      // a row the search found
    readonly property color textOnSettingsMatch: MaterialColors.onTertiaryContainer
    readonly property color settingsControl: MaterialColors.primary               // switch on, slider
    readonly property color textOnSettingsControl: MaterialColors.onPrimary
    readonly property color settingsHandleActive: MaterialColors.primaryContainer          // a switch's handle on, hovered or pressed
    readonly property color settingsHandleOffActive: MaterialColors.onSurfaceVariant       // ... off
    readonly property color settingsHandleDisabledOn: MaterialColors.surface
    readonly property color settingsTrack: MaterialColors.surfaceContainerHighest // switch off, slider rest
    readonly property color settingsTrackOutline: MaterialColors.outline
    readonly property color settingsSliderInactive: MaterialColors.secondaryContainer // M3 slider, past the handle
    readonly property color settingsChoice: MaterialColors.secondaryContainer     // an unselected choice (tonal)
    readonly property color textOnSettingsChoice: MaterialColors.onSecondaryContainer
    readonly property color settingsChoiceSelected: MaterialColors.secondary
    readonly property color textOnSettingsChoiceSelected: MaterialColors.onSecondary
    readonly property color settingsDanger: MaterialColors.error
    // home screen (Hiki's main screen: hiki/docs/ui-sidebar.md "Content pane"): the tag tree on the window
    //  surface, the documents in a rounded pane on the plain surface
    readonly property color homePane: MaterialColors.surface
    readonly property color homeTitle: MaterialColors.onSurface
    readonly property color homeSubtle: MaterialColors.onSurfaceVariant
    readonly property color cardPlaceholder: MaterialColors.surfaceContainerHighest  // a filled card
    readonly property color cardOutline: MaterialColors.outlineVariant
    readonly property color cardGlyph: MaterialColors.onSurfaceVariant              // a document without a preview
    readonly property color cardHover: MaterialColors.onSurface
    // FAB menu (M3 Expressive, primary): the FAB and the items in the primary container, the close button
    //  it turns into in primary
    readonly property color fab: MaterialColors.primaryContainer
    readonly property color textOnFab: MaterialColors.onPrimaryContainer
    readonly property color fabClose: MaterialColors.primary
    readonly property color textOnFabClose: MaterialColors.onPrimary
    readonly property color homeSearchField: MaterialColors.surfaceContainerHigh
    // paper chooser (the Add Page menu's first group, Create Notebook's Pages popup): tiles on the menu's
    //  surface, the picked one in the toolbar's selected colors
    readonly property color paperTileLabel: menuText
    readonly property color paperTileSelected: selectedContainer
    readonly property color textOnPaperTileSelected: iconOnSelected
    readonly property color paperCategoryLabel: menuIcon
    readonly property color paperMoreOutline: vibrant ? MaterialColors.onTertiaryContainer : MaterialColors.outlineVariant  // the "More" tile's frame
    readonly property color paperOneToOneLabel: MaterialColors.outline  // "1:1" over the paper, any theme
    // Create Notebook: the Cover and Pages tiles are connected surfaces on the dialog
    readonly property color notebookTile: MaterialColors.surfaceContainerHighest
    readonly property color notebookTileLabel: MaterialColors.onSurface
    readonly property color noCoverOutline: MaterialColors.outlineVariant  // an outlined card
    readonly property color noCoverText: MaterialColors.onSurfaceVariant
    readonly property color tagChip: MaterialColors.secondaryContainer
    readonly property color textOnTagChip: MaterialColors.onSecondaryContainer
    readonly property color addTagChipOutline: MaterialColors.outlineVariant  // an assist chip
    readonly property color textOnAddTagChip: MaterialColors.onSurface
    readonly property color iconOnAddTagChip: MaterialColors.primary
    readonly property color dialogError: MaterialColors.error
    readonly property color swatchSelectedRing: MaterialColors.primary
    // snackbar (M3): inverse surface
    readonly property color snackbarContainer: MaterialColors.inverseSurface
    readonly property color textOnSnackbar: MaterialColors.inverseOnSurface
    // navigation bar (NavigationBar.qml): its readouts in the toolbar's content color, a field being typed
    //  in outlined like a focused text field
    readonly property color navReadoutText: iconOnToolbar
    readonly property color navFieldText: menuText          // typed text, onSurface as in every field
    readonly property color navFieldOutline: fieldOutlineFocused
    // elevation level 3 (Hiki: shadow 6 dp): the shadow role, at the selection popup's softness
    readonly property color shadow: Qt.alpha(MaterialColors.shadow, 0.45)
    readonly property int shadowOffsetY: 3
    readonly property int shadowBlur: 8

    // --- state layers (flat, no ripple) ---
    readonly property real hoverStateOpacity: 0.08
    readonly property real pressedStateOpacity: 0.10
    readonly property real focusStateOpacity: 0.10     // the row the keyboard is on
    readonly property real disabledContentOpacity: 0.38
    readonly property real disabledContainerOpacity: 0.10  // a button's; a switch's track 0.12
    readonly property real disabledTrackOpacity: 0.12

    // --- floating toolbar ---
    readonly property int toolbarHeight: 48        // M3 says 64; Hiki's deliberate 48
    readonly property int toolbarPaddingV: 4       // (toolbarHeight - buttonSize) / 2
    // leading and trailing space: the same as above and below (user decision 2026-12-08; M3 says 8)
    readonly property int toolbarPaddingH: toolbarPaddingV
    readonly property int toolbarMargin: 24        // from the window edge
    readonly property int buttonSpacing: 4         // between items in one toolbar (M3)
    readonly property int segmentGap: 2            // where two toolbars meet, side by side or stacked
    readonly property int innerCorner: 8           // corners facing the neighbouring toolbar
    readonly property int innerCornerHovered: 12   // ... while the toolbar is hovered

    // --- toolbar buttons: no container, a round fill when selected ---
    readonly property int buttonSize: 40
    readonly property int iconSize: 20
    readonly property int pressWidening: 6         // a pressed button springs this much wider (user: smaller, faster)
    readonly property int pressedCorner: 16        // ... its corners from round (20) to 16
    readonly property int minSpringMs: 80          // a quick tap still shows the spring
    readonly property int swatchSize: 24           // a color dot in its 40 button
    readonly property var presetLineWidths: [2, 4, 7]  // the thickness presets, thin to thick, as bars
    readonly property int dashCount: 2                // a dashed bar's dashes
    readonly property int dashGap: 4
    readonly property int lineStyleWidth: 4           // the bar in a line style button
    readonly property int dividerHeight: 20

    // --- typography (M3 type scale) ---
    readonly property string fontFamily: "Satoshi"    // the ugui UI font, until the Qt UI picks its own
    readonly property string titleFontFamily: "Satoshi Variable"  // headline titles: page, dialog, Settings
    // heavier than the Medium body text (user asked for about 550; Satoshi's 550 is hardly distinguishable
    //  from 500, 600 is the first step that reads as bolder).  Set as font.variableAxes only: font.weight on
    //  this family snaps to a named instance (550 -> Bold)
    readonly property int titleWeight: 600
    readonly property int labelLargeSize: 14           // menu items, tabs, snackbar action
    readonly property int labelLargeWeight: Font.Medium
    readonly property int bodyMediumSize: 14           // snackbar text
    readonly property int labelMediumSize: 12

    // --- menus (Hiki's HikiMenu, M3 Expressive vertical menu) ---
    readonly property int menuMinWidth: 112
    readonly property int menuMaxWidth: 280
    readonly property int homeMenuMinWidth: 180       // a document's and a tag's menu (user: 112 too narrow, x1.5+)
    readonly property int dropdownMinWidth: 200       // a menu field's menu (user decision 2026-12-08)
    readonly property int menuItemHeight: 48
    readonly property int menuGroupPadding: 4         // all sides (Hiki, user decision 2026-11-14)
    readonly property int menuItemPaddingH: 12
    readonly property int menuItemGap: 2
    readonly property int menuIconSize: 20
    readonly property int menuIconLabelGap: 8
    readonly property int menuTrailingGap: 8
    readonly property int menuGroupGap: 2             // groups are separate surfaces, connected
    readonly property int menuOuterCorner: 16
    readonly property int menuInnerCorner: 8          // where two groups meet
    readonly property int menuItemEndCorner: 12       // an item at the menu's top or bottom (16 - padding)
    readonly property int menuItemInnerCorner: 4
    readonly property int menuItemActiveCorner: 12    // hovered, pressed, selected
    readonly property int menuOffset: 4               // from the button that opened it
    readonly property int toolbarMenuGap: segmentGap  // a toolbar's menu below it, joined like a segment (user 2026-12-08)
    readonly property int menuShadowOffsetY: 2        // elevation level 2
    readonly property int menuShadowBlur: 6
    // a group's label row (Hiki's HikiMenu group label: 32 high, labelLarge in the icon color)
    readonly property int menuGroupLabelHeight: 32

    // --- the tag menu (TagMenu.qml): Hiki's search menu (the /embed menu, LinkPropertyPicker): one menu group
    //  with its label, an outlined search field (LinkSearchField) and a short scrolling list, at the menu's
    //  max width; tag rows are Hiki's checkbox items ---
    readonly property int tagMenuWidth: menuMaxWidth
    readonly property int tagMenuVisibleRows: 5       // then the list scrolls (user: a short list, not the whole tree)
    readonly property int tagMenuIndent: 16           // per tree level (Hiki's tree rows)
    // a menu's search field is a segment of its own (Hiki HikiMenuScope.field / MenuFieldSegment): a stadium
    //  with the menu's elevation, as tall as a one-item group, no border; its icon and text start where the
    //  items' icons and labels start (user: "a detached item that is fully round")
    readonly property int menuSearchFieldHeight: 56   // FieldSegmentHeight: item 48 + group padding 4 above and below
    readonly property int menuSearchFieldIconInset: 16   // FieldHorizontalPadding: group 4 + item 12
    readonly property int menuSearchFieldIconSize: 20    // the menu's icon size
    readonly property int menuSearchFieldTextInset: 44   // icon 20 at 16, then IconLabelGap 8
    readonly property int bodyLargeSize: 16
    readonly property int menuCheckboxSize: 18        // M3 checkbox box, in the 20 icon slot
    readonly property int menuCheckboxCorner: 2
    readonly property int menuCheckboxBorder: 2
    readonly property int menuCheckboxGlyphSize: 16
    readonly property int menuScrollbarWidth: 4       // Hiki's overlay scrollbar (ui-search.md "Scrollbar")
    readonly property int menuScrollbarHoverWidth: 6
    readonly property int menuScrollbarHitWidth: 12
    readonly property int menuScrollbarMinLength: 32
    // Hiki's fieldColors, in both styles: the M3 search bar's container
    readonly property color menuSearchContainer: MaterialColors.surfaceContainerHigh
    readonly property color menuSearchText: MaterialColors.onSurface
    readonly property color menuSearchIcon: MaterialColors.onSurfaceVariant   // placeholder and trailing icons
    readonly property color menuCheckboxOutline: menuIcon
    readonly property color menuCheckboxChecked: selectedContainer
    readonly property color iconOnMenuCheckbox: iconOnSelected
    readonly property color menuScrollbarThumb: MaterialColors.outline          // as a drag handle
    readonly property color menuScrollbarThumbPressed: MaterialColors.onSurface
    // the "Place your tag" hint under the toolbar row while tags ride on the pointer
    readonly property int tagHintPaddingH: 16

    // --- top app bar with the tabs ---
    readonly property int topBarHeight: 56
    readonly property int topBarPaddingH: 8
    readonly property int topBarSpacing: 4
    readonly property int iconButtonSize: 40          // M3 small icon button
    readonly property int topBarIconSize: 24
    readonly property int tabHeight: 40
    readonly property int tabPaddingH: 16
    readonly property int tabCorner: 20               // full, where a tab does not meet another (inner: innerCorner)
    readonly property int tabSpacing: segmentGap      // joined, like the toolbars
    readonly property int tabMinWidth: 96             // ugui's floor and cap: the tabs share the strip equally
    // narrower than the smallest tab, the empty surface after the tabs is left out and the tabs take the room
    //  (user: a stub after three tabs looked unfinished)
    readonly property int tabFillerMinWidth: tabMinWidth
    readonly property int tabMaxWidth: 360            //  (user: the wide tabs were better than title-sized)
    readonly property int tabCloseSize: 24            // close button on the active tab
    readonly property int tabCloseIconSize: 16

    // --- sidebar (Hiki: SidebarMetrics.kt) ---
    readonly property int sidebarWidth: 288           // the rail's default width, its padding included
    readonly property int sidebarPaddingH: 12
    readonly property int sidebarPaddingTop: 4        // under the top bar, which has its own 8 below the tabs
    readonly property int sidebarPaddingBottom: 16
    readonly property int sidebarFloatingCorner: 28   // the pane's corner
    readonly property int sidebarFloatingGap: 8       // below the toolbar row
    readonly property int paneCorner: 28              // the canvas pane while the sidebar is pinned
    readonly property int paneMargin: 8               // end and bottom; the sidebar's padding is the gap at its side

    // --- canvas scroller (ScrollerOverlay.qml; ugui: the 40 px scroll-handle icon and the 4 px scroll indicator)
    readonly property int scrollerHandleSize: 40
    readonly property int scrollerHandleIconSize: 24
    readonly property int scrollerHandleIconOverlap: 6     // how far the two chevrons overlap their middle
    readonly property int scrollerIndicatorWidth: 4
    readonly property int scrollerIndicatorMargin: 4       // between the bar and the pane's right edge
    readonly property int scrollerIndicatorMinLength: 60
    readonly property real scrollerRestOpacity: 0.36       // dimmed, once the scrolling stopped
    readonly property int scrollerIdleDelay: 2500          // lit this long after the last scroll
    readonly property int scrollerFadeDuration: 400
    readonly property color scrollerIndicator: MaterialColors.outline
    readonly property color scrollerHandle: MaterialColors.surfaceContainerHighest
    readonly property color scrollerHandleIcon: MaterialColors.onSurfaceVariant

    // --- split view (SplitPanes.qml): the two halves are connected surfaces, the window's frame between them
    readonly property int splitGap: paneMargin             // between the panes, as between pane and window edge
    readonly property int splitInnerCorner: innerCorner    // corners facing the other pane (outer: the pane's)
    readonly property int splitDividerHitSize: 24          // the divider's grab band across the gap
    readonly property int splitHandleThickness: 4          // M3 pane drag handle, at rest
    readonly property int splitHandleThicknessPressed: 12  // ... while dragged
    readonly property int splitHandleLength: 48
    readonly property int splitMinPaneSize: 160            // neither pane drags smaller
    readonly property int splitMarkerWidth: 3              // the ring around the active pane
    readonly property int splitChipHeight: 32
    readonly property int splitChipPaddingH: 12
    readonly property int splitChipMaxWidth: 240
    readonly property int splitChipCloseSize: 24
    readonly property real splitDropPreviewOpacity: 0.5
    readonly property color splitDivider: windowFrame
    readonly property color splitHandle: MaterialColors.outline
    readonly property color splitHandlePressed: MaterialColors.onSurface
    readonly property color splitActiveMarker: currentContainer      // where you are
    readonly property color splitChip: MaterialColors.surfaceContainerHighest
    readonly property color textOnSplitChip: MaterialColors.onSurfaceVariant
    readonly property color splitChipActive: currentContainer
    readonly property color textOnSplitChipActive: textOnCurrent
    readonly property color splitDropPreview: currentContainer
    readonly property color splitPlaceholder: canvas
    readonly property int rowHeight: 40               // pointer; Hiki's touch rows are 48
    readonly property int rowGap: 2
    readonly property int rowIndent: 16               // per outline level, the whole row's start margin
    readonly property int rowPaddingH: 12
    readonly property int rowInnerCorner: 4           // facing the trailing segment, at rest
    readonly property int rowInnerCornerHovered: 8
    readonly property int rowInnerCornerPressed: 12
    readonly property int rowIconSize: 20
    readonly property int rowIconGap: 8
    readonly property int trailingButtonSize: 32
    readonly property int trailingStateLayerSize: 28
    readonly property int trailingSegmentPadding: 2
    readonly property int sectionHeaderPaddingStart: 16
    readonly property int sectionHeaderPaddingTop: 16
    readonly property int sectionHeaderPaddingBottom: 6
    readonly property int sectionHeaderPaddingEnd: 5   // centres its button on the rows' trailing column
    readonly property int sectionHeaderButtonSize: 28
    readonly property int sectionHeaderIconSize: 18
    readonly property int viewSwitchHeight: 40        // the Outline/Layers/Pages connected button group

    // --- the sidebar's Pages view (PagesView.qml; docs/agent/page-management.md, qt-spike.md "Pages view")
    readonly property int pageGridColumns: 2          // as the ugui grid
    readonly property int pageCellPadding: 6          // the thumbnail inside its cell, whose fill marks the current page
    readonly property int pageCellCorner: 16          // concentric with pageThumbCorner at pageCellPadding
    readonly property int pageThumbCorner: 8
    readonly property real pageFrameAspect: cardAspect  // height / width of the frame a page is fitted into
    readonly property int pageNumberHeight: 20        // the number under the thumbnail
    readonly property int pageRingWidth: 3            // a selected page's ring (the ugui selection mark)
    readonly property int pageBadgeSize: 20           // the check badge in select mode
    readonly property int pageBadgeInset: 6           // from the thumbnail's top and end
    readonly property int pageBadgeIconSize: 16
    readonly property int pageBadgeBorder: 2
    readonly property int pageDropBarWidth: 4         // where dragged pages will land
    readonly property real pageDragGhostOpacity: 0.85
    readonly property real pageDragGhostScale: 0.8
    readonly property int pageAutoScrollZone: 40      // a drag this near the grid's top or bottom scrolls it
    readonly property int pageAutoScrollStep: 10      // px per autoscroll tick
    readonly property int pageAutoScrollMs: 16
    readonly property int pageThumbnailDelayMs: 260   // the Pages view opens before its first thumbnail is drawn (drawerOpenMs and a frame)
    readonly property int pageThumbnailPaceMs: 16     // then one per frame
    readonly property int pageFollowPauseMs: 1500     // the grid follows the current page this long after a user scroll
    readonly property int pageSelectLabelWidth: 112   // the select bar's count, fixed so the buttons never slide
    readonly property color pageCellCurrent: currentContainer   // the cell of the page you are on
    readonly property color textOnPageCellCurrent: textOnCurrent
    readonly property color pageNumber: rowSubtle
    readonly property color pageOutline: cardOutline  // around the thumbnail and its placeholder
    readonly property color pageSelectedRing: selectedContainer
    readonly property color pageBadgeChecked: selectedContainer
    readonly property color iconOnPageBadge: iconOnSelected
    readonly property color pageBadgeUnchecked: floatingSidebar  // over the paper, readable on any page
    readonly property color pageBadgeOutline: menuCheckboxOutline
    readonly property color pageDropBar: selectedContainer
    readonly property color pageCellHover: rowText    // state layer
    readonly property color selectBarText: iconOnToolbar
    readonly property color toolbarDanger: menuDanger  // a destructive toolbar button (the select bar's Delete)
    // --- dialog (M3 basic dialog) ---
    readonly property int dialogWidth: 312
    readonly property int dialogCorner: 28
    readonly property int dialogPadding: 24
    readonly property int dialogTitleSize: 24
    readonly property int fieldHeight: 56
    readonly property int fieldCorner: 4
    readonly property int fieldPaddingH: 16
    readonly property int textButtonHeight: 40
    readonly property int textButtonPaddingH: 12
    // the core's message boxes (MessageDialog.qml): M3's dialog width range is 280-560, and a dialog keeps
    //  this far from the window's edges (a long message scrolls inside it)
    readonly property int messageDialogMaxWidth: 560
    //  On a phone (compactWindow) 16: at 48 a 360 wide phone left a dialog 264, less than a form column
    readonly property int dialogWindowMargin: compactWindow ? dialogWindowMarginCompact : 48
    readonly property int dialogWindowMarginCompact: 16
    // the window's width, set by Main.qml: what the dialogs' margins and form columns size themselves by on a
    //  phone (compactWidthMax, "phone layout" below)
    property real windowWidth: 0
    readonly property bool compactWindow: windowWidth > 0 && windowWidth < compactWidthMax
    // the core's busy box (ProgressDialog.qml) and page prompt (PageNumberDialog.qml): fixed, so a longer
    //  message ("page 10 of 120") never resizes the box between pages (the ugui box reserves 420)
    readonly property int progressDialogWidth: 400

    // --- settings (Hiki: ui-settings.md, SettingsDialog.kt) ---
    readonly property int settingsWideWindow: 840      // from here a dialog, below it full screen
    readonly property int settingsWindowInset: 80      // the dialog: the window less this, up to the caps
    readonly property int settingsMaxWidth: 1120
    readonly property int settingsMaxHeight: 840
    readonly property int settingsSplitWidth: 760      // below it the list and the page take turns
    readonly property int settingsSidebarWidth: 304
    readonly property int settingsSidebarWidthFullScreen: 280
    readonly property int settingsSidebarPaddingH: 12
    readonly property int settingsSidebarPaddingTop: 12
    readonly property int settingsSidebarPaddingBottom: 16
    readonly property int settingsHeaderHeight: 56
    readonly property int settingsHeaderSize: 28       // headlineMedium
    readonly property int searchFieldHeight: 48
    readonly property int searchFieldIconInset: 16
    readonly property int searchFieldTextInset: 52     // icon 20 at 16, then 16
    readonly property int searchFieldAbove: 4
    readonly property int searchFieldBelow: 8
    readonly property int settingsGroupLabelPaddingStart: 16
    readonly property int settingsGroupLabelPaddingTop: 16
    readonly property int settingsGroupLabelPaddingBottom: 6
    readonly property int settingsCategoryHeight: 48
    readonly property int settingsResultHeight: 40
    readonly property int settingsResultIndent: 48     // a result's label under its category's label
    readonly property int settingsListGap: 2
    readonly property int settingsListOuterCorner: 16
    readonly property int settingsListInnerCorner: 4
    readonly property int settingsCategoryIconInset: 16
    readonly property int settingsCategoryLabelInset: 48
    readonly property int settingsPaneMargin: 8        // top, end and bottom
    readonly property int settingsPaneCorner: 20       // concentric with the dialog's 28
    readonly property int settingsPageMaxWidth: 720
    readonly property int settingsPagePaddingTop: 32
    readonly property int settingsPagePaddingH: 40
    readonly property int settingsPagePaddingHNarrow: 16
    readonly property int settingsPagePaddingBottom: 64
    readonly property int settingsTitleSize: 32
    readonly property int settingsTitleLineHeight: 40
    readonly property int settingsSectionGap: 24
    readonly property int settingsTextInset: 16        // every text starts this far inside the content edge
    readonly property int settingsCloseInset: 12       // the close button from the pane's top and end
    readonly property int settingRowMinHeight: 56
    readonly property int settingRowPaddingV: 8
    readonly property int settingRowPaddingH: 16
    readonly property int settingRowGap: 16            // between the texts and the control
    readonly property int settingHeadlineSize: 16
    readonly property int settingHeadlineLineHeight: 24
    readonly property int settingSupportingSize: 14
    readonly property int settingSupportingLineHeight: 20
    readonly property int switchWidth: 52
    readonly property int switchHeight: 32
    readonly property int switchHandleOff: 16
    readonly property int switchHandleOn: 24
    readonly property int switchHandlePressed: 28
    readonly property int choiceHeight: 40
    readonly property int choicePaddingH: 16
    readonly property int choiceInnerCorner: 8
    readonly property int settingTextMinWidth: 240     // a control that leaves the texts less goes below them
    readonly property int settingLongTextChars: 90     // a slider goes below a description longer than this
    readonly property int sliderTrackHeight: 16
    readonly property int sliderHandleWidth: 4
    readonly property int sliderHandleHeight: 44
    readonly property int sliderWidth: 240
    readonly property int maxSearchResults: 5          // per category in the sidebar, then "N more"
    readonly property int matchPulseMs: 600
    readonly property real matchPulseOpacity: 0.16

    // --- home screen ---
    readonly property int homeHeaderHeight: 72        // title row inside the pane
    readonly property int homePanePadding: 24         // the grid and header from the pane's edges
    readonly property int homeTitleSize: 24           // headlineSmall
    readonly property int homeCountSize: 16           // the document count after the title
    readonly property int homeCountGap: 12            // title to count
    readonly property int homeSearchWidth: 280
    // M3 Expressive motion scheme springs (androidx ExpressiveMotionTokens), for MotionSpring: stiffness
    //  (mass 1) and damping ratio
    readonly property real fastSpatialStiffness: 800
    readonly property real fastSpatialDamping: 0.6
    readonly property real fastEffectsStiffness: 3800
    readonly property real fastEffectsDamping: 1.0
    readonly property real slowEffectsStiffness: 800
    readonly property real slowEffectsDamping: 1.0
    readonly property real foldDamping: 1.0             // a tree fold: fast spatial stiffness, no overshoot
    readonly property real defaultEffectsStiffness: 1600  // shape changes on press (SplitButton)
    readonly property real defaultEffectsDamping: 1.0
    // split FAB: androidx compose material3 SplitButtonMediumTokens (docs/agent/qt-spike.md "Split FAB")
    readonly property int splitFabHeight: 56          // ContainerHeight
    readonly property int splitFabGap: 2              // BetweenSpace
    readonly property int splitFabInnerCorner: 4      // InnerCornerCornerSize (extra small)
    readonly property int splitFabInnerCornerActive: 12  // InnerPressed/InnerHoveredCornerCornerSize (medium)
    readonly property int splitFabLeadingPadding: 24  // LeadingButtonLeading/TrailingSpace
    readonly property int splitFabIconGap: 8          // icon to label (ButtonDefaults.IconSpacing)
    readonly property int splitFabTrailingWidth: 56   // 15 + a 26 chevron + 15
    readonly property int splitFabChevronSize: 26     // TrailingIconSize
    // FAB menu sizes: androidx compose material3 FabMenuBaselineTokens (docs/agent/qt-spike.md "FAB menu")
    readonly property int fabSize: 56                 // M3 FAB; open, a 56 circle (the menu's close button)
    readonly property int fabCorner: 16
    readonly property int fabIconSize: 24
    readonly property int fabMargin: 24               // from the pane's corner
    readonly property int fabMenuItemHeight: 56
    readonly property int fabMenuItemPaddingStart: 24
    readonly property int fabMenuItemPaddingEnd: 24
    readonly property int fabMenuItemIconGap: 8       // ItemIconLabelSpace
    readonly property int fabMenuItemIconSize: 24
    readonly property int fabMenuCloseSize: 56        // CloseButtonContainerWidth/Height
    readonly property int fabMenuCloseIconSize: 20
    readonly property int fabMenuLabelSize: 16        // titleMedium
    readonly property int fabMenuGap: 4               // between items (ItemBetweenSpace)
    readonly property int fabMenuToButton: 8          // last item to the close button (CloseButtonBetweenSpace)
    readonly property int cardMinWidth: 160           // the grid fits as many columns as keep cards this wide
    readonly property int cardGap: 20                 // between cards, both ways
    readonly property int cardCorner: 12              // the preview's corners
    readonly property int cardTextGap: 8              // preview to title
    readonly property int cardTitleSize: 14
    readonly property int cardMetaSize: 12
    readonly property int cardTextHeight: 38          // title and meta lines below the preview
    readonly property real cardAspect: 1.41421356     // height / width: A-series paper, cover.h PREVIEW_ASPECT
    readonly property int coverBandWidth: 14          // a cover's band along the spine
    readonly property int cardGlyphSize: 40           // the glyph on a document without a preview
    // home screen select mode (docs/agent/ui-floating-bar.md, "Selection marks on cards"): ring 3, badge 24
    //  8 in from the preview's top and end, 16 check; colors as the Pages view's marks
    readonly property int cardRingWidth: 3
    readonly property int cardBadgeSize: 24
    readonly property int cardBadgeInset: 8
    readonly property int cardBadgeIconSize: 16
    readonly property real cardBadgeBorder: 1.5
    readonly property color cardSelectedRing: selectedContainer
    readonly property color cardBadgeChecked: selectedContainer
    readonly property color iconOnCardBadge: iconOnSelected
    readonly property color cardBadgeUnchecked: pageBadgeUnchecked  // over any page or cover
    readonly property color cardBadgeOutline: pageBadgeOutline
    readonly property int homeSelectLabelWidth: 140   // the select bar's count, fixed so the buttons never slide
    readonly property int homeGroupLabelHeight: 32    // "Matches all / some selected tags" over each group

    // --- paper chooser (docs/agent/qt-spike.md "Add Page chooser"): the ugui tiles' geometry
    //  (addpagemenu.cpp TILE_W less padding, TILE_PREVIEW_H), so the 1:1 half shows as much ruling ---
    readonly property int paperPreviewWidth: 148
    readonly property int paperPreviewHeight: 76
    readonly property int paperMoreWidth: 64          // the recent row's "More" tile, which has no preview
    readonly property int paperTilePadding: 4
    readonly property int paperTileCorner: menuItemActiveCorner
    readonly property int paperPreviewCorner: paperTileCorner - paperTilePadding  // concentric: previews and More's frame (user)
    readonly property int paperTileGap: menuItemGap
    readonly property int paperLabelGap: 2            // preview to label
    readonly property int paperLabelSize: labelMediumSize
    readonly property int paperOneToOneSize: 9
    readonly property int paperOneToOneInset: 3
    readonly property int paperTilesPerRow: 3         // the grid (TILES_PER_ROW)
    readonly property int paperRecentColumns: 3       // the recent row: at most 3 to a row, 2 rows, "More" last
    readonly property int paperRecentRows: 2
    readonly property int paperCategoryWidth: 72      // the grid's category label column
    readonly property int paperHeaderHeight: 48       // the grid's back / title / Margin line row
    readonly property int paperMoreIconSize: 24

    // --- Create Notebook (CreateNotebookDialog.qml; the ugui newdocdialog.cpp tile sizes) ---
    readonly property int notebookDialogWidth: 640
    readonly property int notebookPreviewWidth: 110
    readonly property int notebookPreviewHeight: 156  // notebookPreviewWidth * cardAspect
    readonly property int notebookTilePadding: 8
    readonly property int notebookTileCorner: menuOuterCorner
    readonly property int notebookTileInnerCorner: innerCorner  // where the two tiles meet
    readonly property int notebookPreviewCorner: 8
    readonly property int notebookCoverBandWidth: 10
    readonly property int notebookFieldsMinWidth: 240
    readonly property int notebookRowGap: 12          // between the fields' rows
    readonly property int coverSwatchWidth: 30        // the cover popup's swatches (SWATCH_W x SWATCH_H)
    readonly property int coverSwatchHeight: 42
    readonly property int coverSwatchBandWidth: 4
    readonly property int coverSwatchCorner: 4
    readonly property int coverSwatchColumns: 6
    readonly property int coverSwatchSpacing: 6
    readonly property int swatchRingWidth: 2
    readonly property int tagChipHeight: 32           // M3 input chip
    readonly property int tagChipCorner: 8
    readonly property int tagChipPaddingH: 12
    readonly property int tagChipIconSize: 18
    readonly property int tagChipSpacing: 8

    // --- floating row below the top bar ---
    readonly property int toolbarTopMargin: 8         // below the top bar (user: 12 was large)
    readonly property int selectionBarOffset: 12      // from the selection's corner

    // --- Paper Patch panel (RegionPanel.qml): toolbars beside the selected patch ---
    // from the patch's outline: clear of the core-drawn handles past it (size handles ~16 past the corners,
    //  the rotate grip 24 above, each with a ~13 hit radius), so the panel never covers one
    readonly property int regionPanelGap: 32
    // its spacing slider, inside a toolbar: the Settings slider's track, a handle as tall as a button
    readonly property int toolbarSliderHandleHeight: buttonSize
    readonly property int toolbarSliderTrackHeight: sliderTrackHeight
    readonly property int toolbarSliderPaddingH: 8     // between the track's ends and the toolbar's
    // the kind drop-down button (Hiki's BlockKindButton: 12 padding, the label at least 64 wide)
    readonly property int regionKindButtonPaddingH: 12
    readonly property int regionKindGap: 8             // between icon, label and chevron
    readonly property int regionKindLabelMinWidth: 64
    readonly property int regionSpacingLabelWidth: 32  // the spacing's number, at most three digits
    readonly property color toolbarSliderActive: selectedContainer
    readonly property color toolbarSliderInactive: MaterialColors.secondaryContainer
    readonly property int toolbarSliderHandleGap: 4    // the track stops this far from each side of the handle
    // uneven lines (RegionLineMarks.qml): the strip along the patch's left edge where line marks are placed,
    //  as wide as a button so a finger hits it; a mark is a dot, a filled-in line a short tick
    readonly property int regionMarkStripWidth: buttonSize
    readonly property int regionMarkSize: 14
    readonly property int regionMarkHitRadius: 16      // a press this close to a mark takes it
    readonly property int regionMarkDragThreshold: 4   // movement before a press on a mark is a drag, not a tap
    readonly property int regionLineTickLength: 12
    readonly property int regionLineTickWidth: 2
    readonly property color regionMarkStrip: Qt.alpha(toolbarContainer, 0.85)
    readonly property color regionMark: selectedContainer
    readonly property color regionMarkOutline: iconOnSelected
    readonly property color regionLineTick: iconOnToolbar

    // --- History panel (HistoryPanel.qml; ugui's ButtonDragTimeline, docs/agent/history-panel.md): lanes
    //  stacked under the toolbar, each a ruler of ticks under a fixed mark ---
    readonly property int historyTickSpacing: 20       // one tick of drag is one step (ugui TIMELINE_STEP_PX)
    readonly property int historyLaneHeight: toolbarHeight
    readonly property int historyLanePaddingH: 20      // the ruler (ticks, name, count) from the lane's rounded ends, inside the toolbar padding
    readonly property int historyLabelTop: 4           // ... and from its top, inside the toolbar padding
    readonly property int historyCountGap: 8           // the step count keeps this clear of the name
    readonly property int historyTickBaseline: 4       // every tick grows up from here, above the lane's bottom padding
    readonly property int historyTickWidth: 2
    readonly property int historyTickHeight: 7
    readonly property int historyEndTickWidth: 3       // the history's ends: heavier and taller, same color
    readonly property int historyEndTickHeight: 12
    readonly property int historyMarkWidth: 4          // the fixed mark at the centre: where you are now
    readonly property int historyMarkHeight: 18
    readonly property int historyLabelWeight: Font.Normal
    readonly property int historyArmedLabelWeight: Font.Bold
    readonly property int historyEdgeSize: 24          // this close to the window edge keeps stepping (ugui TIMELINE_EDGE_PX)
    readonly property int historyEdgeRepeatMs: 110
    readonly property int historyScrollDuration: 90    // the ticks slide a step under the mark
    readonly property int historyHintHeight: 32        // the first-run hint, a short toolbar of its own
    readonly property color historyLaneArmed: currentContainer  // the lane a drag acts in: where you are
    readonly property color textOnHistoryLaneArmed: textOnCurrent
    readonly property color historyLaneContent: iconOnToolbar     // the lane not armed: quieter, its ticks more so
    readonly property color historyLaneTick: vibrant ? iconOnToolbar : MaterialColors.outline
    readonly property color historyMark: selectedContainer       // the active position stays primary
    readonly property color historyHintText: iconOnToolbar

    // --- crop dialog (CropDialog.qml, the ugui ImageCropDialog; docs/agent/screenshot.md) ---
    readonly property int cropDialogMaxWidth: 820      // ugui's size, less cropDialogInset from the window
    readonly property int cropDialogMaxHeight: 720
    readonly property int cropDialogInset: 20
    readonly property int cropDialogPadding: 16        // the image area is wide; dialogPadding's 24 wastes it
    readonly property int cropSectionGap: 12           // header, image, shape bar, layer toggles
    readonly property int cropImageInset: 24           // a corner handle sits wholly inside the image area
    readonly property int cropImageCorner: 16          // the image area's surface
    readonly property real cropMaxZoom: 2              // a small capture is never blown up past 2x
    readonly property int cropHandleRadius: 11
    readonly property int cropHandleBorder: 2
    readonly property int cropOutlineWidth: 2
    readonly property int cropTouchRadius: 30          // a press this close to a handle drags it
    readonly property int cropEdgeTouchRadius: 14      // this close to a polygon edge inserts a point there
    readonly property int cropHintWidth: 190           // fixed, so the shape bar never changes width
    readonly property int cropRadiusSliderWidth: 120
    readonly property int highlighterSliderWidth: 120    // the highlighter opacity slider (default; More menu: the menu width)
    readonly property int highlighterLabelWidth: 48      // its percent label, with the toolbar padding
    readonly property int sliderPreviewIntervalMs: 16    // a dragged slider previews at most once a frame (highlighter opacity)

    // --- shape bar (ShapeBar.qml): while a polyline or curve is being placed, docked at the bottom ---
    readonly property int shapeBarDetachedGap: 8        // Cancel and Done from the options, apart rather than joined
    readonly property int shapeBarFitSliderWidth: 120   // the curve's fit, the crop dialog's radius slider width
    readonly property int shapeBarAboveNavigation: 8    // lifted above the navigation bar where the two would meet
    readonly property color shapeBarDoneContainer: selectedContainer   // Done: the primary action, filled (icon iconOnSelected)
    readonly property real cropShadeOpacity: 0.7       // the backdrop over what the shape cuts away
    readonly property real cropHandleRestOpacity: 0.75
    // the image area (its own surface on the dialog), and the shade over the cut-away part
    //  dark: surfaceContainer, a step below the dialog's surfaceContainerHigh (Lowest was near-black); light keeps Lowest
    readonly property color cropBackdrop: MaterialColors.dark ? MaterialColors.surfaceContainer : MaterialColors.surfaceContainerLowest
    readonly property color cropOutline: selectedContainer
    readonly property color cropHandle: vibrant ? MaterialColors.onTertiary : MaterialColors.onPrimary
    // paper, not UI: the capture is transparent where its paper was, shown on white as it looks on light paper
    readonly property color cropPaper: Qt.rgba(1, 1, 1, 1)
    readonly property color cropHint: iconOnToolbar
    // the layer toggles: a connected button group like Settings' choices
    readonly property color cropToggle: settingsChoice
    readonly property color textOnCropToggle: textOnSettingsChoice
    readonly property color cropToggleSelected: settingsChoiceSelected
    readonly property color textOnCropToggleSelected: textOnSettingsChoiceSelected

    // --- Scan Document (ScanDialog.qml, the ugui ScanDialog; docs/agent/document-scanning.md) ---
    readonly property int scanDialogMaxWidth: 720      // ugui's size, less scanDialogInset from the window
    readonly property int scanDialogMaxHeight: 820
    readonly property int scanDialogInset: cropDialogInset
    readonly property int scanDialogPadding: cropDialogPadding
    readonly property int scanSectionGap: cropSectionGap  // header, image or grid, choices, bottom row
    readonly property int scanImageInset: cropImageInset  // a corner handle sits wholly inside the image area
    readonly property int scanImageCorner: cropImageCorner
    readonly property int scanHandleRadius: 11         // ugui's HANDLE_RADIUS
    readonly property int scanHandleBorder: 2
    readonly property int scanOutlineWidth: 2
    readonly property real scanHandleRestOpacity: 0.5  // ugui: half white at rest, solid while dragged
    // a dragged corner moves this fraction of the pointer's travel (ScanCornerWidget's DRAG_RATIO): placed more
    //  finely than a finger points, and never under the finger.  Making it 1 undoes both.
    readonly property real scanDragRatio: 0.4
    // curved sides: each side's middle handle (a corner handle with a bar along the side) and the chip that
    //  straightens a bent side again, just inside its handle (document-scanning.md "Curved pages")
    readonly property int scanEdgeHandleMarkLength: 12
    readonly property int scanEdgeHandleMarkWidth: 3
    readonly property int scanEdgeResetSize: 36        // a touch target, larger than the handle it sits by
    readonly property int scanEdgeResetGap: 6          // between the handle and the chip
    readonly property int scanEdgeResetIconSize: 20
    readonly property color scanEdgeReset: cropHandle
    readonly property color scanEdgeResetPressed: dialogContainer
    readonly property color scanEdgeResetIcon: cropOutline
    readonly property int scanLoupeSize: 150           // the magnifier while a corner is dragged (ugui LOUPE_SIZE)
    readonly property real scanLoupeZoom: 3            // logical px per photo px (ugui LOUPE_ZOOM)
    readonly property int scanLoupeInset: 8            // from the image area's top and side
    readonly property int scanLoupeCorner: 12
    readonly property int scanLoupeCrossArm: 10        // the crosshair at the exact point being placed
    readonly property real scanLoupeCrossWidth: 1.5
    // the review grid: a fixed slot per page, so rows line up whatever shape the pages are (ugui THUMB_W/H)
    readonly property int scanThumbWidth: 132
    readonly property int scanThumbHeight: 176
    readonly property int scanCellPadding: 8
    // the result preview after Done on the review: the finished page eases in over the grid, stays, fades out
    readonly property int scanPreviewInDuration: 220
    readonly property int scanPreviewHoldDuration: 800
    readonly property int scanPreviewOutDuration: 250
    readonly property real scanPreviewStartScale: 0.88
    readonly property real scanPreviewInset: 0.9         // fraction of the grid's area the page may fill
    readonly property int scanAddIconSize: 40          // the "+" on the grid's last, empty page
    readonly property int scanAddCorner: pageThumbCorner
    readonly property int scanBarMargin: toolbarMargin  // the floating bar from the grid's bottom right
    readonly property int scanCountLabelWidth: pageSelectLabelWidth  // fixed, so the buttons never slide
    readonly property color scanBackdrop: cropBackdrop  // the photo's and the preview's own surface
    readonly property color scanOutline: cropOutline
    readonly property color scanHandle: cropHandle
    readonly property color scanChoice: settingsChoice  // filters: a connected button group, one picked
    readonly property color textOnScanChoice: textOnSettingsChoice
    readonly property color scanChoiceSelected: settingsChoiceSelected
    readonly property color textOnScanChoiceSelected: textOnSettingsChoiceSelected
    readonly property color scanAddPage: scanChoice     // the "+" page: a tappable well, not a page
    readonly property color iconOnScanAddPage: textOnScanChoice
    // the pipette: its own button after the filter group, and the hint chip over the photo while it is armed
    //  (a snackbar's inverse surface, so it reads over any photo)
    readonly property int scanPaperButtonGap: 8
    readonly property int scanHintMargin: 12          // the chip's gap above the photo area's bottom edge
    readonly property int scanPickLoupeGap: 32        // the pipette's loupe above the pointer (a fingertip's room)
    readonly property int scanPickLoupeRing: 8        // its ring, drawn in the sampled color
    readonly property color scanHint: snackbarContainer
    readonly property color textOnScanHint: textOnSnackbar
    // the desktop camera (CameraDialog.qml, the ugui CameraDialog)
    readonly property int cameraDialogMaxWidth: 800    // ugui's size
    readonly property int cameraDialogMaxHeight: 640
    readonly property int cameraPollMs: 30             // CameraDialog's POLL_MS: frames are taken, not pushed
    readonly property color cameraMessage: dialogText

    // --- Create Link (LinkDialog.qml, the ugui LinkDialog; docs/agent/links.md) ---
    readonly property int linkDialogWidth: 420
    readonly property int linkSectionGap: 16           // between the connected groups: type, target, colour
    readonly property int linkRowHeight: menuItemHeight
    readonly property int linkListGap: segmentGap      // rows are separate surfaces, joined
    readonly property int linkListOuterCorner: settingsListOuterCorner
    readonly property int linkListInnerCorner: settingsListInnerCorner
    readonly property int linkListMaxRows: 5           // then the outline / document list scrolls
    readonly property int linkIndent: rowIndent        // per outline level
    readonly property int linkPageCountWidth: 64       // "of 123" after the page stepper
    // a row at rest is a surface on the dialog's; the picked target is the active item (primary)
    readonly property color linkRow: MaterialColors.surface
    readonly property color textOnLinkRow: MaterialColors.onSurface
    readonly property color linkRowSubtle: MaterialColors.onSurfaceVariant
    readonly property color linkRowSelected: selectedContainer
    readonly property color textOnLinkRowSelected: iconOnSelected
    readonly property color linkChoice: menuChoice
    readonly property color textOnLinkChoice: textOnMenuChoice
    readonly property color linkChoiceSelected: menuChoiceSelected
    readonly property color textOnLinkChoiceSelected: textOnMenuChoiceSelected

    // --- pen quick settings (OptionsRow) and their menus (ColorMenu, PenWidthMenu, PenOptionsMenu) ---
    // a width's preview bar: the widths shown together are drawn relative to each other, not to the page's
    //  line spacing (a real-size bar would barely differ): the thinnest of the set at presetLineMin, the
    //  thickest at presetLineMax, the rest between by the logarithm of their width, so equal widths look
    //  equal and a pen's 1 / 1.6 / 3 and a marker's wide set both stay apart.  Only the preview: the pen
    //  writes at its real width (relative ones follow the page's line spacing in the core)
    readonly property real presetLineMin: 1.5
    readonly property real presetLineMax: 8
    function penPreviewLine(width, widths) {
        var lowest = Infinity, highest = 0
        for (var i = 0; i < widths.length; ++i) {
            var entry = Number(widths[i])
            if (entry > 0) {
                lowest = Math.min(lowest, entry)
                highest = Math.max(highest, entry)
            }
        }
        if (!(width > 0) || highest <= lowest)
            return presetLineMin + (presetLineMax - presetLineMin) / 2
        var fraction = Math.log(width / lowest) / Math.log(highest / lowest)
        return presetLineMin + (presetLineMax - presetLineMin) * Math.max(0, Math.min(1, fraction))
    }
    function presetWidths(presets) {
        var widths = []
        for (var i = 0; i < (presets || []).length; ++i)
            widths.push(presets[i].width)
        return widths
    }
    // the menus' panels: Hiki's ChoicePalette (select/ChoicePalette.kt) at the menu's max width
    readonly property int penMenuWidth: menuMaxWidth
    readonly property int colorCellSize: 40           // Hiki's swatch target
    readonly property int colorCellDot: 28            // ... and its dot
    readonly property int colorCellDotCorner: 10      // the dot hovered or current (round at rest)
    readonly property int colorGridColumns: 6
    readonly property int colorGridSpacing: 4
    readonly property int colorSliderHeight: 28       // Hiki's HueSlider track
    readonly property int colorSliderHandleWidth: 4
    readonly property int colorSliderHandleHeight: 36
    readonly property int colorSliderHandleBorder: 2  // the menu colour around the handle
    readonly property int colorSliderHandleCorner: 2
    readonly property int colorSliderGap: 12          // above and below each slider
    readonly property int colorPreviewSize: 32        // the colour the sliders give, beside them
    readonly property int colorSliderLabelWidth: 40   // H / S / L and its number
    readonly property int colorValueWidth: 36
    readonly property int menuLabelPaddingTop: 8      // a panel's small label (Hiki's labelMedium caption)
    readonly property int menuLabelPaddingBottom: 4
    readonly property int menuPanelPadding: 8         // a custom panel's sides inside its group
    readonly property int stepperButtonSize: 40       // the - and + of a number field segment
    readonly property int stepperValueWidth: 72
    readonly property int menuActionPaddingH: 16      // Cancel / Apply
    readonly property int menuActionHeight: 40
    readonly property color menuCaption: menuIcon         // a segment's label, a slider's name and value
    readonly property string monoFontFamily: "monospace"
    readonly property color colorCellRing: selectedContainer   // the current colour: a ring 3 outside its dot
    readonly property int colorCellRingInset: 3
    readonly property color colorCellOutline: swatchOutline
    readonly property color menuActionFilled: vibrant ? MaterialColors.onTertiaryContainer : MaterialColors.primary  // Apply: a filled button
    readonly property color textOnMenuActionFilled: vibrant ? MaterialColors.tertiaryContainer : MaterialColors.onPrimary
    readonly property color menuAction: menuActionFilled     // Cancel and other text buttons in a menu
    readonly property color menuChoice: MaterialColors.secondaryContainer   // an unselected segment (tonal)
    readonly property color textOnMenuChoice: MaterialColors.onSecondaryContainer
    readonly property color menuChoiceSelected: selectedContainer          // the active item stays primary
    readonly property color textOnMenuChoiceSelected: iconOnSelected
    readonly property int menuChoiceHeight: choiceHeight
    readonly property int menuChoiceInnerCorner: choiceInnerCorner

    // --- Page Setup, Change Margin, Theme (PageSetupDialog, MarginDialog, ThemeDialog; the ugui RulingDialog,
    //  MarginDialog, ThemeDialog): connected lists of rows on the dialog, Settings' rows on its pane ---
    readonly property color formRow: MaterialColors.surface      // one row of a connected list
    readonly property color textOnFormRow: MaterialColors.onSurface
    readonly property color formSubtle: MaterialColors.onSurfaceVariant
    readonly property color formWarning: MaterialColors.error   // "This page size will clip content!"
    readonly property color formPreview: notebookTile            // the well a preview sits in
    readonly property int formRowHeight: 48
    readonly property int formRowPaddingH: 16
    readonly property int formColumnWidth: 300
    readonly property int formSectionGap: 16                     // between two lists
    readonly property int formPreviewPadding: 12
    readonly property int formPreviewCorner: settingsListOuterCorner
    readonly property int formCaptionGap: 8
    readonly property int formSwatchSize: 24
    readonly property int numberFieldWidth: 64
    readonly property int numberButtonSize: 32
    readonly property int pageSetupPreviewWidth: 220             // the ugui PREVIEW_SIDE_W x H, less the well's padding
    readonly property int pageSetupPreviewHeight: 300
    readonly property int marginPreviewWidth: 200                // the ugui MARGIN_PREVIEW_W x H, likewise
    readonly property int marginPreviewHeight: 260
    readonly property int themeTileWidth: 150                    // the ugui THUMB_W x THUMB_H
    readonly property int themeTileHeight: 112
    readonly property int themeTilePadding: 6
    readonly property int formTextFieldWidth: 200                // a text field as a row's control (TextFieldRow)
    // --- whiteboard (WhiteboardDialog, WhiteboardInfoDialog, WaitDialog; the ugui syncdialog.cpp) ---
    readonly property int whiteboardDialogWidth: 400
    readonly property int whiteboardUserRowsMax: 6               // then the info dialog's user list scrolls
    readonly property int themeTileCorner: 16
    readonly property int themePreviewCorner: themeTileCorner - themeTilePadding  // concentric
    readonly property int themeColumns: 4
    readonly property int themeTileGap: 4
    readonly property int themeRingWidth: 3
    readonly property color themeTileCurrent: currentContainer  // the document's theme: where you are
    readonly property color textOnThemeTileCurrent: textOnCurrent
    readonly property color themeTileRing: selectedContainer    // the theme picked: the active item

    // --- the "Fit" hint over a pane being zoomed (FitHint.qml) ---
    readonly property int fitHintHeight: 48
    readonly property int fitHintPaddingH: 24
    readonly property int fitHintTextSize: 18

    // --- snackbar ---
    readonly property int snackbarHeight: 48
    readonly property int snackbarCorner: 4
    readonly property int snackbarPaddingH: 16
    readonly property int snackbarMargin: 24
    readonly property int snackbarDurationMs: 4000

    // --- input diagnostics (InputDiagnostics.qml): a developer readout, styled as the snackbar's inverse surface ---
    readonly property color diagnosticsContainer: Qt.alpha(MaterialColors.inverseSurface, 0.85)
    readonly property color textOnDiagnostics: MaterialColors.inverseOnSurface
    readonly property int diagnosticsCorner: 8
    readonly property int diagnosticsPadding: 8
    readonly property int diagnosticsMargin: 8
    readonly property int diagnosticsTextSize: 10
    readonly property real diagnosticsMaxWidthFraction: 0.7   // of the window

    // --- tooltips (PlainTooltip.qml, RichTooltip.qml): androidx Compose material3 Tooltip.kt and
    //  tokens/PlainTooltipTokens.kt, RichTooltipTokens.kt ---
    // plain: on any button the mouse rests on (Tooltips.qml), never from touch
    readonly property color tooltipContainer: MaterialColors.inverseSurface
    readonly property color textOnTooltip: MaterialColors.inverseOnSurface
    readonly property int tooltipCorner: 4                 // CornerExtraSmall
    readonly property int tooltipPaddingH: 8
    readonly property int tooltipPaddingV: 4
    readonly property int tooltipMinWidth: 40
    readonly property int tooltipMinHeight: 24
    readonly property int tooltipMaxWidth: 200             // TooltipDefaults.plainTooltipMaxWidth
    readonly property int tooltipAnchorGap: 4              // SpacingBetweenTooltipAndAnchor
    readonly property int tooltipWindowMargin: 4           // kept this far inside the window
    readonly property int bodySmallSize: 12                // tooltip text (M3 bodySmall: 12/16)
    readonly property int bodySmallLineHeight: 16
    // Compose shows a hover tooltip on Enter at once; the task asked for M3's short delay, so a hover that
    //  merely crosses a toolbar does not flash one tip after another
    readonly property int tooltipDelayMs: 500
    readonly property int tooltipZ: 10000                  // over every popup in the overlay
    readonly property int richTooltipZ: -1                 // a help tip: under the popups (z 0) in the overlay
    // rich: the first-run help tips (ugui's arrow popups), surfaceContainer at elevation level 2
    readonly property color richTooltipContainer: MaterialColors.surfaceContainer
    readonly property color richTooltipSubhead: MaterialColors.onSurfaceVariant
    readonly property color richTooltipText: MaterialColors.onSurfaceVariant
    readonly property color richTooltipAction: MaterialColors.primary
    readonly property int richTooltipCorner: 12            // CornerMedium
    readonly property int richTooltipPaddingH: 16          // RichTooltipHorizontalPadding
    readonly property int richTooltipSubheadTop: 28        // HeightToSubheadFirstLine (to the baseline)
    readonly property int richTooltipTextTop: 24           // HeightFromSubheadToTextFirstLine
    readonly property int richTooltipTextBottom: 16        // TextBottomPadding
    readonly property int richTooltipActionHeight: 36      // ActionLabelMinHeight
    readonly property int richTooltipActionBottom: 8       // ActionLabelBottomPadding
    readonly property int richTooltipMaxWidth: 320         // TooltipDefaults.richTooltipMaxWidth
    readonly property int titleSmallSize: 14               // the subhead (M3 titleSmall: 14/20 medium)
    readonly property int bodyMediumLineHeight: 20
    // the options rows' Help popup (HelpPopup.qml): a rich tooltip card listing the row's items
    readonly property int helpPaddingV: 12
    readonly property int helpRowGap: 12
    readonly property int helpIconGap: 12
    readonly property int helpReopenGuardMs: 300   // a tap on Help right after a close does not reopen it

    // --- navigation bar (NavigationBar.qml; the ugui status bar): bottom left (centred on a phone),
    //  toolbarMargin from the side edge ---
    // from the bottom: as little as possible (user decision 2026-12-18).  The home indicator's safe area counts
    //  toward it rather than adding to it, so the bar sits right above the indicator (Main.qml)
    readonly property int navigationBarBottomMargin: 8
    readonly property int navReadoutPaddingH: 8       // a readout's text from its 40 high slot's ends
    readonly property int navFieldOutlineWidth: 2     // a readout being typed in (M3 focused text field)
    // the zoom button's horizontal drag, ugui's numbers: zoom * zoomDragBase ^ (zoomDragRate * dx px)
    readonly property real zoomDragBase: 1.25
    readonly property real zoomDragRate: 0.05

    // --- phone layout (docs/agent/qt-spike.md, "Phone layout") ---
    // A window narrower than this is compact: the phone layout.  From the widths the wide layout needs:
    //  the library's docked rail (sidebarWidth 288) beside a pane holding one card column and its header
    //  (2 x homePanePadding + cardMinWidth + cardGap = 228, the header's title, Sort, Select and search ~300),
    //  and the editor's toolbar row with the full side toolbars (92 and 180, toolbarMargin 24 each) around a
    //  tool bar of at least Pan, Pen, Eraser and the overflow plus Undo / Redo (~240): both come to ~600, which
    //  is also M3's compact window class (< 600 dp).  Phones in portrait (360-430) are compact, an iPad in
    //  portrait (744+) is not, nor is a desktop window unless it is dragged that narrow.
    readonly property int compactWidthMax: 600
    readonly property int compactToolbarMargin: 8      // the toolbar row from the screen's edges
    // the least room between the centred tool bar and the page toolbars either side (wide); below it tools
    //  collapse.  On a phone the three are joined instead, segmentGap apart
    readonly property int toolbarRowGap: 8
    // the tools' overflow ("… ^"): a button wider by a chevron, its icon the collapsed tool in hand if any
    readonly property int overflowChevronSize: 16
    readonly property int overflowButtonWidth: buttonSize + overflowChevronSize - buttonSpacing
    // the width a floating toolbar of `count` buttons takes (padding, buttons, the gaps between): the toolbar
    //  row's collapse counts with this rather than with live widths, which a pressed button's spring changes
    function toolbarWidthFor(count, extraWidth) {
        return 2 * toolbarPaddingH + count * buttonSize + Math.max(0, count - 1) * buttonSpacing
            + (extraWidth ? extraWidth + (count > 0 ? buttonSpacing : 0) : 0)
    }
    readonly property int drawerWidth: sidebarWidth    // the library rail and the editor sidebar as a modal drawer
    // the drawer's surface: the window's, which the docked rail sits on (M3's modal drawer: surfaceContainerLow;
    //  the rail's own tone keeps its selected rows reading the same); the scrim behind it is `scrim`
    readonly property color drawerContainer: windowFrame
    readonly property int drawerOpenMs: 250            // M3 drawer: emphasized decelerate in, accelerate out
    readonly property int drawerCloseMs: 200
    readonly property int drawerMaxWidthInset: 56      // the drawer never takes more than the screen less this (M3)
    readonly property int drawerCorner: sidebarFloatingCorner   // its corners on the open side (M3: large, 16; Hiki's pane 28)
    readonly property int homeHeaderHeightCompact: 120 // title row, then the search field under it
    readonly property int homePanePaddingCompact: 16   // the grid and header from the pane's edges on a phone
    readonly property int homeSelectLabelWidthCompact: 96   // the select bar's count on a phone ("12 selected")
    readonly property int cardMinWidthCompact: 136     // two columns from a 360 phone up (cardMinWidth 160 gave one)
    readonly property int cardGapCompact: 12
    readonly property int snackbarAboveBar: 8          // the snackbar above the navigation bar on a phone

    // --- motion (M3 Expressive fast spatial spring; effects as short tweens) ---
    readonly property real spatialSpring: 5.0      // SpringAnimation.spring
    readonly property real spatialDamping: 0.32    // below critical: the slight overshoot of the expressive scheme
    readonly property real pressSpring: 9.0        // a toolbar button's press: stiffer than spatialSpring
    readonly property real pressDamping: 0.45
    readonly property int effectsDuration: 150     // color, opacity
}

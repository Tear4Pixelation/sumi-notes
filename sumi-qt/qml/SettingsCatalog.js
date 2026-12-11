.pragma library

// The Settings dialog's catalog (Hiki's SettingsCatalog.kt): which page and section each preference is
//  on, and the other words a person might search for it by.  The settings themselves - type, title,
//  description, range, choices - come from the core's <pref> list (res_ui.cpp prefInfoXML), so a new
//  pref shows up without being listed here: on its group's page, in an "Other" section, found by its
//  title and description only.  List it here to place it and give it aliases.
// A search word matches a setting when it is in the setting's title, description, choice labels or
//  keywords, or in its page's label or keywords; at least one word must be the setting's own (docs/agent/qt-spike.md, "Settings").

var navGroups = ["Writing", "App"]

var categories = [
    { id: "pages", label: "Pages", icon: "ic_menu_document", navGroup: "Writing",
      subtitle: "New pages, how they grow and how they scroll",
      keywords: "page paper sheet canvas document",
      sections: [
          { title: "Size", settings: ["pageSize", "growDown", "growRight", "growWithPen", "growExtraLines"] },
          { title: "Scrolling", settings: ["viewMode", "collapsePageEnds"] },
          { title: "Ink", settings: ["highlighterOpacity", "eraseOnImage"] } ] },
    { id: "input", label: "Pen & Touch", icon: "ic_menu_draw", navGroup: "Writing",
      subtitle: "What the pen, fingers and mouse do, and how strokes are cleaned up",
      keywords: "input stylus pencil finger hand tablet wacom apple pencil",
      sections: [
          { title: "Pen", settings: ["penButtonMode", "dropFirstPenPoint", "useWintab"] },
          { title: "Touch and mouse", settings: ["singleTouchMode", "multiTouchMode", "mouseMode", "panFromEdge", "palmThreshold"] },
          { title: "Stroke quality", settings: ["inputSmoothing", "inputCurveFit", "inputSimplify", "strokeSimplify"] } ] },
    { id: "ruled", label: "Ruled Tools", icon: "ic_menu_toggle_ruled", navGroup: "Writing",
      subtitle: "Insert space, reflow and the other tools that work along the lines",
      keywords: "ruled lines ruling lined wrap words text",
      sections: [
          { title: "Insert space", settings: ["reflow", "insSpaceErase", "separatorEndsReflow", "minWordSep"] },
          { title: "Lines", settings: ["columnDetectMode", "blankYRuling"] } ] },
    { id: "shapes", label: "Shapes", icon: "ic_menu_shapes", navGroup: "Writing",
      subtitle: "Recognizing shapes, scratching out and editing them",
      keywords: "shape geometry drawing diagram",
      sections: [
          { title: "Recognition", settings: ["shapeSnapDelay", "shapeSnapTriangle", "shapeSnapPolyline", "shapeAngleSnap", "shapeCurveTightness"] },
          { title: "Scratch out", settings: ["liftScratchOut", "liftScratchOutLevel"] },
          { title: "Editing", settings: ["shapeEditAfterDraw", "shapeDrawThrough", "shapeCornerRadius"] } ] },
    { id: "interface", label: "Interface", icon: "ic_menu_view", navGroup: "App",
      subtitle: "Theme, tabs, toolbars and the cursor",
      keywords: "ui user interface look appearance display screen",
      sections: [
          { title: "Appearance", settings: ["uiTheme", "topTabBar", "drawCursor"] },
          { title: "Tools", settings: ["popupToolbar", "simpleLasso", "autoHideScroller"] },
          { title: "Device", settings: ["haptics", "keepScreenOn", "backKeyEnabled", "volButtonMode"] } ] },
    { id: "library", label: "Library", icon: "ic_menu_folder", navGroup: "App",
      subtitle: "Where documents are kept and how they open",
      keywords: "library documents files folder notebooks browser list",
      sections: [
          { title: "Documents", settings: ["libraryPath", "reopenLastDoc", "savePrompt", "thumbFirstPage", "docListSiloed"] },
          { title: "PDF import", settings: ["pdfImportDPI", "pdfImportLossy"] } ] },
    { id: "advanced", label: "Advanced", icon: "ic_menu_settings2", navGroup: "App",
      subtitle: "Rendering, file format, collaboration and resetting",
      keywords: "advanced expert developer debug",
      sections: [
          { title: "Saving", settings: ["autoSaveInterval", "docFileExt", "savePicScaled"] },
          { title: "Rendering", settings: ["sRGB", "screenDPI"] },
          { title: "Collaboration", settings: ["syncServer"] },
          { title: "Reset", settings: ["resetPrefs", "clearDocPrefs"] },
          { title: "Expert", settings: ["configEdit", "inputDiagnostics", "scanFeedback"] } ] },
    { id: "about", label: "About", icon: "ic_menu_help", navGroup: "App",
      subtitle: "",
      keywords: "about version build license credits help",
      sections: [
          { title: "", settings: ["aboutVersion", "aboutWrite", "aboutLicense"] },
          { title: "Help and updates", settings: ["help", "checkUpdate", "updateCheck"] } ] }
]

// which page a pref the catalog does not place goes on, by its <pref> group
var categoryOfGroup = {
    "General": "pages", "Input": "input", "Ruled Tools": "ruled", "Shapes": "shapes",
    "User Interface": "interface", "Document List": "library", "Advanced": "advanced"
}

// prefs the Settings do not offer as rows of their own: showAdvPrefs is the ugui dialog's own (here
//  everything shows); Config Edit, Reset Prefs and About Sumi are buttons that became configEdit,
//  resetPrefs/clearDocPrefs and the About page
//  linuxWayland, glRender and undoCircleSteps are prefs the Qt host does nothing with (Qt reads the pen through
//  its own input stack, renders through Qt Quick, and the undo dial was never wired in the core), so a row for
//  them would be a switch that changes nothing
var hidden = ["showAdvPrefs", "Config Edit", "Reset Prefs", "About Sumi", "linuxWayland", "glRender", "undoCircleSteps"]

// per setting: keywords (aliases), and for the rows that are not prefs, kind and texts.
//  kind "action": a row that does something (danger: in the error color); "info": text only.
//  requires: prefs that must be on (non-zero) for this one to do anything; the row is dimmed while one is off
//  omitChoices: values of an enum pref this UI does not offer; valueAlias: a stored value it shows as another
var settings = {
    // --- Pages ---
    pageSize: { keywords: "a4 letter paper format dimensions new page default width height" },
    growDown: { keywords: "extend expand longer infinite endless vertical height automatic" },
    growRight: { keywords: "extend expand wider horizontal width automatic" },
    growWithPen: { keywords: "extend expand edge margin automatic stroke near" },
    growExtraLines: { keywords: "blank space empty room bottom autoexpand padding lines below" },
    viewMode: { keywords: "scroll layout continuous single page vertical horizontal paging swipe" },
    collapsePageEnds: { keywords: "hide empty space shrink gap compact" },
    highlighterOpacity: { keywords: "marker highlight transparency transparent translucent strength alpha" },
    eraseOnImage: { keywords: "eraser rubber delete picture photo pdf background" },
    // --- Pen & Touch ---
    penButtonMode: { keywords: "stylus side barrel button eraser right click secondary" },
    dropFirstPenPoint: { keywords: "hook blob dot start glitch first point" },
    useWintab: { keywords: "wacom windows ink driver tablet pressure" },
    singleTouchMode: { keywords: "finger one finger draw with finger pan scroll gesture" },
    multiTouchMode: { keywords: "pinch zoom two finger gesture scroll" },
    mouseMode: { keywords: "mouse trackpad touchpad click drag pointer" },
    panFromEdge: { keywords: "swipe edge scroll gesture border" },
    palmThreshold: { keywords: "palm rejection hand resting wrist accidental touch" },
    inputSmoothing: { keywords: "smooth jitter shaky wobble stabilize stabilizer" },
    inputCurveFit: { keywords: "smooth curve bezier jagged pixel stairs" },
    inputSimplify: { keywords: "points reduce fewer precision detail" },
    strokeSimplify: { keywords: "points reduce file size smaller compress detail" },
    linuxWayland: { keywords: "linux wayland xwayland sub pixel subpixel precision" },
    // --- Ruled Tools ---
    reflow: { keywords: "wrap word wrap text flow next line insert space" },
    insSpaceErase: { keywords: "remove space delete erase close gap" },
    separatorEndsReflow: { keywords: "separator divider horizontal rule line end stop" },
    minWordSep: { requires: ["reflow"], keywords: "word gap spacing break distance between words" },
    columnDetectMode: { keywords: "columns column detection layout tall strokes" },
    blankYRuling: { keywords: "line height spacing blank plain unruled" },
    // --- Shapes ---
    shapeSnapDelay: { keywords: "hold recognize recognition snap autoshape auto shape line rectangle circle ellipse" },
    shapeSnapTriangle: { requires: ["shapeSnapDelay"], keywords: "triangle recognize snap three corners" },
    shapeSnapPolyline: { requires: ["shapeSnapDelay"], keywords: "polyline polygon segments corners square root zigzag recognize" },
    shapeAngleSnap: { keywords: "straight horizontal vertical diagonal 45 degrees angle align" },
    shapeCurveTightness: { keywords: "curve smooth round fitted spline tightness" },
    liftScratchOut: { requires: ["shapeSnapDelay"], keywords: "scribble scratch out cross out erase delete gesture" },
    liftScratchOutLevel: { requires: ["shapeSnapDelay", "liftScratchOut"], keywords: "scribble scratch out sensitivity eager careful" },
    shapeEditAfterDraw: { keywords: "handles select selected edit adjust after drawing" },
    shapeDrawThrough: { keywords: "deselect selection draw shape tool press outside" },
    shapeCornerRadius: { keywords: "rounded corners radius round rectangle" },
    // --- Interface ---
    uiTheme: { keywords: "dark mode light mode night appearance colors colours black white" },
    // Off is not offered: the Qt UI has nowhere else for the home button, View and the overflow menu (ugui's
    //  Off moves them onto the toolbar), so a bar is always there; a stored Off (from ugui) shows as Library only
    topTabBar: { keywords: "tabs tab bar open documents top bar multiple documents", omitChoices: [0], valueAlias: { "0": 1 } },
    drawCursor: { keywords: "cursor pointer crosshair mouse hover" },
    popupToolbar: { keywords: "selection toolbar popup floating menu context menu" },
    simpleLasso: { keywords: "lasso selection dotted outline preview fill" },
    undoCircleSteps: { keywords: "undo redo dial wheel history steps rotation" },
    autoHideScroller: { keywords: "scrollbar scroll bar handle hide fade" },
    keepScreenOn: { keywords: "screen sleep lock dim awake display timeout" },
    backKeyEnabled: { keywords: "android back button navigation" },
    volButtonMode: { keywords: "volume keys buttons hardware page turn undo zoom" },
    // --- Library ---
    libraryPath: { keywords: "folder location directory path storage where documents saved move" },
    reopenLastDoc: { keywords: "open last document startup start resume restore" },
    savePrompt: { keywords: "ask save confirm close prompt question" },
    thumbFirstPage: { keywords: "thumbnail preview cover title page" },
    docListSiloed: { keywords: "restrict folder sandbox navigation browse outside" },
    pdfImportDPI: { keywords: "pdf resolution quality dpi sharp import" },
    pdfImportLossy: { keywords: "pdf compress jpeg size quality blurry import" },
    // --- Advanced ---
    autoSaveInterval: { keywords: "autosave auto save backup interval minutes seconds" },
    docFileExt: { keywords: "file format extension svg svgz html type save as" },
    savePicScaled: { keywords: "image picture photo resolution downscale file size" },
    glRender: { keywords: "gpu opengl hardware acceleration graphics rendering" },
    sRGB: { keywords: "color gamma linear blending srgb rendering" },
    screenDPI: { keywords: "dpi scale scaling zoom ui size display density" },
    syncServer: { keywords: "whiteboard collaboration share sync server realtime real time" },
    resetPrefs: { kind: "action", danger: true, title: "Reset preferences",
        description: "Every setting back to its default",
        keywords: "reset defaults restore factory clear preferences settings" },
    clearDocPrefs: { kind: "action", title: "Clear document settings",
        description: "Settings saved in the open document, such as its pen and page size",
        keywords: "reset document config clear doc config" },
    configEdit: { kind: "action", title: "Edit a config value",
        description: "Set any setting by its config key, including ones not listed here",
        keywords: "config key value raw expert hidden edit xml" },
    // the host's own switch (SettingRow reads and writes SumiCanvas.haptics, config `haptics`); only a phone has a motor
    haptics: { kind: "switch", title: "Haptic feedback",
        description: "A light tick when something snaps or a long press opens a menu (iPhone and Android phones)",
        keywords: "haptic haptics vibration vibrate feedback tick taptic" },
    // the host's own switch, not a core pref (SettingRow reads and writes SumiCanvas.inputDiagnostics)
    inputDiagnostics: { kind: "switch", title: "Input diagnostics",
        description: "Show every pen, touch and mouse event the canvas receives, with its device and where it went",
        keywords: "debug pen stylus pencil touch finger mouse events input log diagnostics developer" },
    // the host's own switch (SettingRow reads and writes the config key scanFeedback): a "Detected badly" button on the
    //  scan review, which saves the photo and its corners for the developer (docs/agent/document-scanning.md)
    scanFeedback: { kind: "switch", title: "Scan feedback",
        description: "Show a Detected badly button when scanning, which saves the photo and its corners to a report folder",
        keywords: "scan document detection corners report feedback bad page edges developer" },
    // --- About ---
    aboutVersion: { kind: "info", title: "Sumi", keywords: "version build" },
    aboutWrite: { kind: "info", title: "Based on Write by Stylus Labs",
        description: "styluslabs.com", keywords: "write stylus labs credits original" },
    aboutLicense: { kind: "info", title: "Free software under the GNU Affero General Public License v3",
        keywords: "license licence agpl gpl open source free software" },
    help: { kind: "action", title: "Help",
        description: "Open the introduction document",
        keywords: "help manual guide introduction tutorial documentation how to" },
    // the ugui Preferences' Check for Update button: the answer comes as a message box
    checkUpdate: { kind: "action", title: "Check for update",
        description: "Ask the update server whether a newer version is out",
        keywords: "update new version check now online download" },
    updateCheck: { keywords: "update new version weekly check online" }
}

// --- search ---

// lower case, accents dropped: "Résumé" matches "resume"
function normalize(text) {
    return String(text || "").toLowerCase().normalize("NFD").replace(/[̀-ͯ]/g, "")
}

function queryWords(query) {
    return normalize(query).split(/\s+/).filter(function(word) { return word !== "" })
}

// every word in one of the texts (all already normalized)
function matchesAll(words, haystack) {
    for (var i = 0; i < words.length; ++i) {
        if (haystack.indexOf(words[i]) < 0)
            return false
    }
    return true
}

function matchesAny(words, haystack) {
    for (var i = 0; i < words.length; ++i) {
        if (haystack.indexOf(words[i]) >= 0)
            return true
    }
    return false
}

// the text with the matched characters in bold, as rich text (the rest escaped); Hiki says weight 600,
//  which the UI font does not have
function highlight(text, words) {
    text = String(text || "")
    if (words.length === 0)
        return escapeHtml(text)
    var normalized = normalize(text)
    // normalize() can change a string's length (a decomposed accent); then nothing is marked
    var marks = new Array(text.length)
    if (normalized.length === text.length) {
        for (var i = 0; i < words.length; ++i) {
            var from = 0, at
            while ((at = normalized.indexOf(words[i], from)) >= 0) {
                for (var j = at; j < at + words[i].length; ++j)
                    marks[j] = true
                from = at + words[i].length
            }
        }
    }
    var result = "", open = false
    for (var k = 0; k < text.length; ++k) {
        if (!!marks[k] !== open) {
            result += open ? "</b>" : "<b>"
            open = !open
        }
        result += escapeHtml(text[k])
    }
    return open ? result + "</b>" : result
}

function escapeHtml(text) {
    return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
}

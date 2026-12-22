.pragma library

// The Settings dialog's catalog (Hiki's SettingsCatalog.kt): which page and section each preference is
//  on, and the other words a person might search for it by.  The settings themselves - type, title,
//  description, range, choices - come from the core's <pref> list (res_ui.cpp prefInfoXML), so a new
//  pref shows up without being listed here: on its group's page, in an "Other" section, found by its
//  title and description only.  List it here to place it and give it aliases.
// A search word matches a setting when it is in the setting's title, description, choice labels or
//  keywords, or in its page's label or keywords; at least one word must be the setting's own (docs/agent/qt-spike.md, "Settings").
// Layout (Settings restructure, 2026-12-11): the first pages hold what a student looks for, in words; numbers,
//  units and troubleshooting are on Advanced.  Several rows are "composite": one choice made of several config
//  keys (page growth, scratch-out, PDF quality ...), read and written through the keys the core always had, so
//  an old config shows as the nearest choice and nothing is migrated.

var navGroups = ["Settings", "App"]

var categories = [
    { id: "general", label: "General", icon: "ic_menu_view", navGroup: "Settings",
      subtitle: "Look, tabs and device",
      keywords: "ui user interface look appearance display screen interface",
      sections: [
          { title: "Appearance", settings: ["uiTheme", "tabsWhileWriting", "drawCursor"] },
          { title: "Device", settings: ["haptics", "keepScreenOn"] } ] },
    { id: "input", label: "Pen & Touch", icon: "ic_menu_draw", navGroup: "Settings",
      subtitle: "What your pen, fingers and mouse do",
      keywords: "input stylus pencil finger hand tablet wacom apple pencil touch",
      sections: [
          { title: "Fingers", settings: ["singleTouchMode", "multiTouchMode", "panFromEdge"] },
          { title: "Pen", settings: ["penButtonMode"] },
          { title: "Palm", settings: ["palmRejection"] },
          { title: "Mouse", settings: ["mouseMode"] },
          { title: "Strokes", settings: ["inputSmoothing", "inputCurveFit", "strokeSimplify"] } ] },
    { id: "paper", label: "Paper", icon: "ic_menu_document", navGroup: "Settings",
      subtitle: "New pages and how they grow and scroll",
      keywords: "page pages paper sheet canvas document",
      sections: [
          { title: "New pages", settings: ["pageSize"] },
          { title: "Growing", settings: ["pageGrowth", "growExtraLines"] },
          { title: "Scrolling", settings: ["viewMode"] } ] },
    { id: "tools", label: "Tools", icon: "ic_menu_shapes", navGroup: "Settings",
      subtitle: "How the tools behave",
      keywords: "tool tools shape shapes eraser highlighter selection insert space ruled",
      sections: [
          { title: "Shapes", settings: ["holdForShape", "shapeSnapTriangle", "shapeSnapPolyline", "straightenLines", "scratchOut"] },
          { title: "Eraser", settings: ["eraseOnImage"] },
          { title: "Highlighter", settings: ["highlighterOpacity"] },
          { title: "Selection", settings: ["popupToolbar"] },
          { title: "Insert space", settings: ["reflow", "insSpaceErase"] } ] },
    { id: "library", label: "Library & Saving", icon: "ic_menu_folder", navGroup: "Settings",
      subtitle: "Where documents are kept and how they open",
      keywords: "library documents files folder notebooks browser list saving save",
      sections: [
          { title: "Library", settings: ["libraryPath", "openWhereLeftOff", "thumbFirstPage"] },
          { title: "New notebooks", settings: ["themeAskOnNew"] },
          { title: "Saving", settings: ["savePrompt"] },
          { title: "PDF import", settings: ["pdfQuality"] } ] },
    { id: "advanced", label: "Advanced", icon: "ic_menu_settings2", navGroup: "App",
      subtitle: "For tuning and troubleshooting",
      keywords: "advanced expert developer debug tuning",
      sections: [
          { title: "Pen input", settings: ["dropFirstPenPoint", "palmThreshold", "inputSimplify"] },
          { title: "Ruled tools", settings: ["minWordSep", "columnDetectMode", "blankYRuling", "separatorEndsReflow"] },
          { title: "Shapes", settings: ["shapeSnapDelay", "shapeAngleSnap", "shapeCurveTightness", "shapeCornerRadius",
              "shapeEditAfterDraw", "shapeDrawThrough"] },
          { title: "Display", settings: ["collapsePageEnds", "collapsePageCue", "simpleLasso", "autoHideScroller"] },
          { title: "Saving", settings: ["autoSaveInterval", "docFileExt", "savePicScaled"] },
          { title: "Collaboration", settings: ["syncServer"] },
          { title: "Troubleshooting", settings: ["inputDiagnostics", "scanFeedback", "configEdit", "clearDocPrefs", "resetPrefs"] } ] },
    { id: "about", label: "About", icon: "ic_menu_help", navGroup: "App",
      subtitle: "",
      keywords: "about version build license credits help",
      sections: [
          { title: "", settings: ["aboutVersion", "aboutWrite", "aboutLicense"] },
          { title: "Help", settings: ["help"] } ] }
]

// which page a pref the catalog does not place goes on, by its <pref> group
var categoryOfGroup = {
    "General": "paper", "Input": "input", "Ruled Tools": "advanced", "Shapes": "tools",
    "User Interface": "general", "Document List": "library", "Advanced": "advanced"
}

// prefs the Settings do not offer as rows of their own:
//  - showAdvPrefs is the ugui dialog's own (here everything shows); Config Edit, Reset Prefs and About Sumi are
//    buttons that became configEdit, resetPrefs/clearDocPrefs and the About page
//  - prefs the Qt host does nothing with, so a row would be a switch that changes nothing: linuxWayland, glRender,
//    screenDPI (Qt reads the pen and scales itself), useWintab (Qt's own tablet input), undoCircleSteps (never
//    wired), docListSiloed (the ugui document list; the Qt library is one folder), sRGB (a correctness switch,
//    no reason for a user to turn it off), backKeyEnabled and volButtonMode (SDL's Android paths; there is no
//    Android Qt build yet)
//  - the keys a composite row below stands for: topTabBar (tabsWhileWriting), growDown/growRight/growWithPen
//    (pageGrowth), liftScratchOut/liftScratchOutLevel (scratchOut), pdfImportDPI/pdfImportLossy (pdfQuality),
//    reopenLastDoc (openWhereLeftOff, which every platform gets; the pref is desktop only)
var hidden = ["showAdvPrefs", "Config Edit", "Reset Prefs", "About Sumi", "linuxWayland", "glRender", "undoCircleSteps",
    "screenDPI", "useWintab", "docListSiloed", "sRGB", "backKeyEnabled", "volButtonMode",
    "topTabBar", "growDown", "growRight", "growWithPen", "liftScratchOut", "liftScratchOutLevel",
    "pdfImportDPI", "pdfImportLossy", "reopenLastDoc"]

// a row that depends on a pref names it in "Needs ..." by this title when the pref itself is not the row the
//  person sees (shapeSnapDelay is the Advanced seconds; the Tools page shows Hold to make a shape)
var requireTitles = { shapeSnapDelay: "Hold to make a shape" }

// the nearest of `choices` to a stored number, or -1 when none is within `tolerance`
function nearestChoice(choices, stored, tolerance) {
    let best = -1, bestDistance = tolerance
    for (const choice of choices) {
        const distance = Math.abs(Number(choice.value) - Number(stored))
        if (distance <= bestDistance) {
            best = choice.value
            bestDistance = distance
        }
    }
    return best
}

// per setting: keywords (aliases), and for the rows that are not prefs, kind and texts.
//  kind "action": a row that does something (danger: in the error color); "info": text only.
//  kind "composite": one control over several config keys; `control` "switch" or `choices` [{label, value}];
//    read(io) gives the value shown, write(value, io) sets the keys, through io.get(name, type),
//    io.set(name, type, value) and io.defaultOf(name).  needsPref: shown only where that pref is (its platform)
//  requires: prefs that must be on (non-zero) for this one to do anything; the row is dimmed while one is off
//  omitChoices: values of an enum pref this UI does not offer; valueAlias: a stored value it shows as another
var settings = {
    // --- General ---
    uiTheme: { keywords: "dark mode light mode night appearance colors colours black white system automatic" },
    // the old Top tab bar: Off is not offered (the Qt UI has nowhere else for the home button, View and the overflow
    //  menu), so of its three values only Library only (1) and Library + Writing (2) are left, which is a switch
    tabsWhileWriting: { kind: "composite", control: "switch", title: "Show tabs while writing",
        description: "Open documents stay as tabs above the page. Off: tabs only in the library",
        keywords: "tabs tab bar top tab bar open documents top bar multiple documents",
        read: io => io.get("topTabBar", "int") === 2,
        write: (value, io) => io.set("topTabBar", "int", value ? 2 : 1) },
    drawCursor: { keywords: "cursor pointer crosshair mouse hover cursor mode hide system custom" },
    keepScreenOn: { keywords: "screen sleep lock dim awake display timeout auto lock" },
    // --- Pen & Touch ---
    singleTouchMode: { keywords: "finger one finger single touch single-touch draw with finger pan scroll gesture" },
    multiTouchMode: { keywords: "pinch zoom two finger multi touch multi-touch gesture scroll" },
    panFromEdge: { keywords: "swipe edge scroll gesture border pan from edge" },
    penButtonMode: { keywords: "stylus side barrel button eraser right click secondary pen button tool" },
    mouseMode: { keywords: "mouse trackpad touchpad click drag pointer mouse input mode" },
    // the exact size is palmThreshold on Advanced; Normal is the iOS default
    palmRejection: { kind: "composite", needsPref: "palmThreshold", title: "Palm rejection",
        description: "Ignores touches as large as a resting hand. Strict also ignores smaller ones. Exact size in Advanced",
        keywords: "palm rejection hand resting wrist accidental touch threshold",
        choices: [{ label: "Off", value: 0 }, { label: "Normal", value: 140 }, { label: "Strict", value: 100 }],
        read: io => {
            const size = io.get("palmThreshold", "float")
            return size <= 0 ? 0 : nearestChoice([{ value: 140 }, { value: 100 }], size, 0.5)
        },
        write: (value, io) => io.set("palmThreshold", "float", value) },
    // the stroke settings stay separate (user decision 2026-12-11): each does something else - smoothing
    //  averages the pen's movement live, curve fitting rounds whole-pixel stair steps live, Store fewer points
    //  thins the finished stroke
    inputSmoothing: { keywords: "smooth smoothing jitter shaky wobble stabilize stabilizer steady lag" },
    inputCurveFit: { keywords: "smooth curve fitting bezier jagged pixel stairs steps" },
    strokeSimplify: { keywords: "points reduce fewer file size smaller compress detail stroke simplification simplify" },
    // --- Paper ---
    pageSize: { keywords: "a4 letter paper format dimensions new page default width height" },
    // growWithPen is the trigger (writing near the edge), growDown/growRight the directions, which insert space
    //  also uses: Off clears only the trigger, so insert space still grows the page down
    pageGrowth: { kind: "composite", title: "Pages grow as you write",
        description: "Writing near the edge makes the page bigger",
        keywords: "grow auto grow extend expand longer infinite endless vertical height wider horizontal width automatic edge",
        choices: [{ label: "Off", value: 0 }, { label: "Down", value: 1 }, { label: "Down and right", value: 2 }],
        read: io => {
            if (!io.get("growWithPen", "bool"))
                return 0
            const down = io.get("growDown", "bool"), right = io.get("growRight", "bool")
            return down && right ? 2 : down ? 1 : right ? 2 : 0
        },
        write: (value, io) => {
            if (value === 0) {
                io.set("growWithPen", "bool", false)
                return
            }
            io.set("growDown", "bool", true)
            io.set("growRight", "bool", value === 2)
            io.set("growWithPen", "bool", true)
        } },
    growExtraLines: { keywords: "blank space empty room bottom autoexpand padding lines below" },
    viewMode: { keywords: "scroll layout continuous single page vertical horizontal paging swipe view mode" },
    // --- Tools ---
    // shapeSnapDelay in steps; the exact seconds are on Advanced.  Normal is the default 0.8
    holdForShape: { kind: "composite", title: "Hold to make a shape",
        description: "Hold the pen still at the end of a stroke to turn it into a line, box or ellipse. Exact time in Advanced",
        keywords: "hold recognize recognition snap autoshape auto shape line rectangle circle ellipse snap to shape after holding",
        choices: [{ label: "Off", value: 0 }, { label: "Quick", value: 0.5 }, { label: "Normal", value: 0.8 },
            { label: "Slow", value: 1.2 }],
        read: io => {
            const seconds = io.get("shapeSnapDelay", "float")
            return seconds <= 0 ? 0 : nearestChoice([{ value: 0.5 }, { value: 0.8 }, { value: 1.2 }], seconds, 0.05)
        },
        write: (value, io) => io.set("shapeSnapDelay", "float", value) },
    shapeSnapTriangle: { requires: ["shapeSnapDelay"], keywords: "triangle recognize snap three corners snap to triangles" },
    shapeSnapPolyline: { requires: ["shapeSnapDelay"], keywords: "polyline polygon segments corners square root zigzag recognize snap to polylines" },
    // shapeAngleSnap as on/off; the tolerance (degrees) is on Advanced, and on comes back to its default
    straightenLines: { kind: "composite", control: "switch", title: "Straighten lines",
        description: "Lines close to level, upright or diagonal snap onto it. Tolerance in Advanced",
        keywords: "straight horizontal vertical diagonal 45 degrees angle align snap lines",
        read: io => io.get("shapeAngleSnap", "float") > 0,
        write: (value, io) => io.set("shapeAngleSnap", "float", value ? (io.defaultOf("shapeAngleSnap") || 8) : 0) },
    // liftScratchOut + liftScratchOutLevel (0 = off, held or not; 1 careful; 2 normal): one choice
    scratchOut: { kind: "composite", requires: ["shapeSnapDelay"], title: "Scratch out to erase",
        description: "Scribble back and forth over ink to delete it: when you hold the pen still at the end, or as soon as it lifts (careful leaves more writing alone)",
        keywords: "scribble scratch out cross out erase delete gesture eagerness sensitivity careful lift without holding",
        choices: [{ label: "Off", value: 0 }, { label: "When holding", value: 1 }, { label: "On lift, careful", value: 2 },
            { label: "On lift", value: 3 }],
        read: io => {
            const level = io.get("liftScratchOutLevel", "int")
            if (level <= 0)
                return 0
            if (!io.get("liftScratchOut", "bool"))
                return 1
            return level === 1 ? 2 : 3
        },
        write: (value, io) => {
            if (value === 0) {
                io.set("liftScratchOutLevel", "int", 0)
                return
            }
            io.set("liftScratchOut", "bool", value >= 2)
            io.set("liftScratchOutLevel", "int", value === 2 ? 1 : 2)
        } },
    eraseOnImage: { keywords: "eraser rubber delete picture photo pdf background image free eraser" },
    highlighterOpacity: { keywords: "marker highlight transparency transparent translucent strength alpha opacity" },
    popupToolbar: { keywords: "selection toolbar popup floating menu context menu popup selection tools" },
    reflow: { keywords: "wrap word wrap text flow next line insert space reflow" },
    insSpaceErase: { keywords: "remove space delete erase close gap erase when removing space" },
    // --- Library & Saving ---
    libraryPath: { keywords: "folder location directory path storage where documents saved move" },
    // reopenLastDoc is both: the tabs that were open come back, and the one you were in shows (scribbleapp.cpp)
    openWhereLeftOff: { kind: "composite", control: "switch", title: "Open where I left off",
        description: "Start with the documents that were open, in the one you were writing in. Off: start in the library",
        keywords: "open last document startup start resume restore reopen last document tabs restore",
        read: io => !!io.get("reopenLastDoc", "bool"),
        write: (value, io) => io.set("reopenLastDoc", "bool", value) },
    thumbFirstPage: { keywords: "thumbnail preview cover title page first page" },
    themeAskOnNew: { keywords: "theme color colour palette ask prompt new notebook document create" },
    savePrompt: { keywords: "ask save confirm close prompt question" },
    // pdfImportDPI + pdfImportLossy: Sharp 300 DPI PNG, Balanced 150 DPI PNG, Small files 150 DPI JPEG
    pdfQuality: { kind: "composite", title: "PDF import quality",
        description: "Sharp keeps small print readable; smaller files are blurrier",
        keywords: "pdf resolution quality dpi sharp import compress jpeg size blurry",
        choices: [{ label: "Sharp", value: 0 }, { label: "Balanced", value: 1 }, { label: "Small files", value: 2 }],
        read: io => io.get("pdfImportLossy", "bool") ? 2 : io.get("pdfImportDPI", "int") >= 300 ? 0 : 1,
        write: (value, io) => {
            io.set("pdfImportDPI", "int", value === 0 ? 300 : 150)
            io.set("pdfImportLossy", "bool", value === 2)
        } },
    // --- Advanced ---
    dropFirstPenPoint: { keywords: "hook blob dot start glitch first point" },
    palmThreshold: { keywords: "palm rejection threshold size hand resting wrist" },
    inputSimplify: { keywords: "points reduce fewer precision detail simplification simplify" },
    minWordSep: { requires: ["reflow"], keywords: "word gap spacing break distance between words minimum reflow word break" },
    columnDetectMode: { keywords: "columns column detection layout tall strokes" },
    blankYRuling: { keywords: "line height spacing blank plain unruled y ruling effective" },
    separatorEndsReflow: { keywords: "separator divider horizontal rule line end stop reflow" },
    shapeSnapDelay: { keywords: "hold seconds time delay snap shape" },
    shapeAngleSnap: { keywords: "straight horizontal vertical diagonal 45 degrees angle tolerance snap" },
    shapeCurveTightness: { keywords: "curve smooth round fitted spline tightness" },
    shapeCornerRadius: { keywords: "rounded corners radius round rectangle" },
    shapeEditAfterDraw: { keywords: "handles select selected edit adjust after drawing" },
    shapeDrawThrough: { keywords: "deselect selection draw shape tool press outside through" },
    collapsePageEnds: { keywords: "hide empty space shrink gap compact collapse" },
    collapsePageCue: { requires: ["collapsePageEnds"], keywords: "hide empty page end fold stack corner wave torn button expand look style" },
    simpleLasso: { keywords: "lasso selection dotted outline preview fill simple" },
    autoHideScroller: { keywords: "scrollbar scroll bar handle hide fade" },
    autoSaveInterval: { keywords: "autosave auto save backup interval minutes seconds" },
    docFileExt: { keywords: "file format extension svg svgz html type save as" },
    savePicScaled: { keywords: "image picture photo resolution downscale file size reduce" },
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
        keywords: "help manual guide introduction tutorial documentation how to" }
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

// UI-related resources for Write

const char* mainWindowSVG = R"#(
<svg class="window" layout="box">
  <!-- rect fill="white" box-anchor="fill" width="20" height="20"/ -->
  <g class="window-layout" box-anchor="fill" layout="flex" flex-direction="column">
    <g id="pen-toolbar-container" box-anchor="hfill" layout="box">
    </g>
    <!-- the top tab bar (topbar.h), stuck to the top: the canvas and its floating toolbar start below it -->
    <g id="top-tabbar-container" box-anchor="hfill" layout="box">
    </g>

    <g id="main-container" box-anchor="fill" layout="box">
      <g class="sub-window-layout" box-anchor="fill" layout="flex" flex-direction="row">
        <g id="scribble-split-layout" box-anchor="fill" layout="flex" flex-direction="column">
          <g id="scribble-focus-container" box-anchor="fill" layout="flex" flex-direction="column">
            <rect id="scribble-focus" class="hrule title background" box-anchor="hfill" width="20" height="2"/>
            <g id="scribble-container" box-anchor="fill" layout="box">
            </g>
          </g>
          <!-- wrap <rect> in <g> so that we don't have to reset size when changing split direction -->
          <g id="scribble-splitter" class="splitter" display="none" box-anchor="hfill">
            <rect class="background" width="10" height="10"/>
          </g>
          <!-- note the use of hfill here, necessary for sizer to work! -->
          <g id="scribble-focus-container-2" display="none" box-anchor="hfill" layout="flex" flex-direction="column">
            <rect id="scribble-focus-2" class="hrule title background inactive" box-anchor="hfill" width="20" height="2"/>
            <g id="scribble-container-2" box-anchor="fill" layout="box">
              <rect id="scribble-split-sizer" fill="none" box-anchor="hfill" width="20" height="400"/>
            </g>
          </g>
        </g>

      </g>  <!-- end sub-window-layout -->
      <!-- overlay widget for dragging selection will be inserted here -->
      <g id="main-toolbar-container" box-anchor="top hfill" layout="box">
      </g>
    </g>  <!-- end main-container -->
    <g id="notify-toolbar-container" box-anchor="hfill" layout="box">
    </g>
  </g>
</svg>
)#";

// covers the second pane of a split view until the user picks what to show there
const char* splitPlaceholderSVG = R"#(
<g class="split-placeholder" box-anchor="fill" layout="box">
  <!-- fill is set from ScribbleArea::BACKGROUND_COLOR so the blank pane matches the canvas -->
  <rect class="split-placeholder-bg" box-anchor="fill" width="20" height="20"/>
  <g class="split-placeholder-items" layout="flex" flex-direction="column"></g>
</g>
)#";

// previous dimensions were 60x60
const char* scribbleScrollerSVG = R"#(
<g class="scribble-scroller" box-anchor="right top">
  <use class="icon" width="40" height="40" xlink:href="icons/ic_scroll_handle.svg" />
</g>
)#";

// note that "exclude" attribute must be lower-case
const char* prefInfoXML = R"#(
<?xml version="1.0"?>
<map>
  <!-- titles and descriptions: one line each, in words a student uses (Settings restructure 2026-12-11,
       docs/agent/qt-spike.md "Settings").  A renamed text also changes in scribbleres/strings/strings.xml -->
  <pref name="penButtonMode" type="int" level="1" group="Input"
      enum="None;Pan;Erase;Select;Insert space"
      enumvals="12;11;13;17;24"
      title="Pen button" description="Tool used while the pen's side button is held" />
  <pref name="mouseMode" type="int" level="1" group="Input" exclude="mobile"
      enum="Ignore;Pan;Draw"
      title="Mouse" description="What the mouse does on the page" />
  <pref name="singleTouchMode" type="int" level="1" group="Input"
      enum="Ignore;Pan;Draw;Erase;Select;Insert space"
      enumvals="0;1;2;13;17;24"
      title="One finger" description="What one finger does on the page; set to Pan the first time a pen is used" />
  <pref name="multiTouchMode" type="int" level="1" group="Input"
      enum="Ignore;Pan;Pan and zoom"
      title="Two fingers" description="What two fingers do on the page" />
  <pref name="panFromEdge" type="bool" group="Input"
      title="Swipe from edge to scroll" description="Swiping in from the screen edge scrolls, even when fingers draw" />
  <pref name="dropFirstPenPoint" type="bool" group="Input"
      title="Ignore first pen point" description="Fixes a dot or hook at the start of strokes on some pens" exclude="ios" />
  <pref name="palmThreshold" type="float" min="0" max="1000" step="1" group="Input" exclude="desktop"
      title="Palm rejection size" description="Touches wider than this are ignored as a resting hand; 0 turns it off" />
  <!-- pref name="pressureScale" type="float" min="0" max="100" step="0.1" group="Input"
      title="Pen pressure scaling" description="Default is 1" / -->
  <pref name="inputSmoothing" type="int" min="0" max="10" group="Input"
      title="Smoothing" description="Steadies a shaky hand by averaging the pen's movement; higher values trail behind the pen" />
  <pref name="linuxWayland" type="bool" group="Input" exclude="mobile"
      title="Use Wayland directly (Linux, experimental)" description="On sdl2-compat, talk to the Wayland compositor instead of Xwayland for sub-pixel pointer positions; restart to apply. Currently crashes at startup" />
  <pref name="inputSimplify" type="int" min="0" max="100" group="Input"
      title="Drop points while drawing (old)" description="Leaves out points closer than this, in 0.05 pixel steps, as you draw; 0 is off. Store fewer points does this better" />
  <pref name="inputCurveFit" type="int" min="0" max="4" group="Input"
      title="Curve fitting" description="Rounds off the tiny stair steps of whole-pixel pen input; 0 is off, 4 strongest" />
  <pref name="strokeSimplify" type="int" group="Input"
      enum="Off;Invisible;Balanced;Aggressive"
      title="Store fewer points" description="Thins out each finished stroke for smaller files; Invisible changes nothing you can see" />
  <pref name="useWintab" type="bool" group="Input"
      title="Use Wintab if available" description="Use Wacom Wintab tablet interface" exclude="mobile,linux,mac" />

  <!-- should be limited to the "chrome", i.e, excluding any behaviors of ScribbleArea -->
  <!-- pref type="label" group="User Interface"
      title="Changes may not take effect until Sumi is restarted." / -->
  <pref name="uiTheme" type="int" group="User Interface"
      enum="System;Dark;Light" enumvals="0;1;2"
      title="Theme" description="Light or dark app, or as the system is set; the paper does not change" />
  <pref name="topTabBar" type="int" level="1" group="User Interface"
      enum="Off;Library only;Library + Writing"
      title="Top tab bar" description="Open documents as tabs along the top of the window" />
  <pref name="popupToolbar" type="bool" group="User Interface"
      title="Selection toolbar" description="Show copy, delete, color and more next to what you select" />
  <pref name="simpleLasso" type="bool" group="User Interface"
      title="Plain lasso" description="Dotted outline only, with no live preview of what will be selected" />
  <!-- pref name="scrollerLocation" type="int" group="User Interface"
      enum="Right;Left" title="Scrollbar position" description="" / -->
  <pref name="autoHideScroller" type="bool" group="User Interface"
      title="Hide scroll handle when idle" description="Off: it only fades" />
  <pref name="undoCircleSteps" type="int" min="1" max="360" step="1" group="User Interface"
      title="Undo dial steps" description="Number of undo/redo steps per revolution of undo dial" />
  <pref name="keepScreenOn" type="bool" group="User Interface" exclude="desktop"
      title="Keep screen on while writing" description="The screen does not sleep while a document is open" />
  <pref name="backKeyEnabled" type="bool" group="User Interface" exclude="desktop,ios"
      title="Back button" description="Turn off if your palm keeps pressing it" />
  <pref name="volButtonMode" type="int" group="User Interface" exclude="desktop,ios"
      enum="None (volume);Undo/Redo;Zoom out/in;Next page/Prev page;Prev page/Next page;Emulate pen button"
      title="Volume buttons" description="" />
  <pref name="drawCursor" type="int" group="User Interface"
      enum="None;Arrow;Pen outline" title="Pen cursor" description="What shows under a hovering pen or mouse" />

  <pref name="thumbFirstPage" type="bool" level="1" group="Document List"
      title="Cover shows first page" description="Library cards show page 1, not the last page viewed" />
  <pref name="savePrompt" type="bool" group="Document List" exclude="mobile"
      title="Ask before saving" description="On close, ask instead of saving automatically" />
  <pref name="reopenLastDoc" type="bool" level="1" group="Document List" exclude="mobile"
      title="Open where I left off" description="Start in the last document instead of the library" />
  <pref name="docListSiloed" type="bool" group="Document List" exclude="desktop,ios"
      title="Restrict to document folder" description="Prevent navigation out of document folder" />
  <pref name="themeAskOnNew" type="bool" group="Document List"
      title="Choose a theme for new notebooks" description="Ask for a color theme each time a notebook is created" />

  <pref name="libraryPath" type="string" level="1" group="Document List" exclude="ios"
      title="Library folder" description="Where documents are kept; changing it moves them" />

  <pref name="pdfImportDPI" type="int" group="Document List"
      enum="Standard (150 DPI);High (300 DPI)" enumvals="150;300"
      title="PDF import resolution" description="DPI at which PDF pages are rendered on import; kept on save" />
  <pref name="pdfImportLossy" type="bool" level="1" group="Document List"
      title="Compress imported PDF pages" description="Smaller files, but blurrier text" />

  <pref name="pageSize" type="pagesize" level="1" group="General"
      title="Page size" description="Size of new pages; they still grow as you write" />
  <pref name="growDown" type="bool" level="1" group="General"
      title="Auto grow page down" description="Allow page height to increase" />
  <pref name="growRight" type="bool" group="General"
      title="Auto grow page right" description="Allow page width to increase" />
  <pref name="growWithPen" type="bool" group="General"
      title="Grow page with strokes" description="Writing near edge of page will enlarge page" />
  <pref name="growExtraLines" type="float" min="0" max="20" step="0.5" group="General"
      title="Blank lines below writing" description="Room kept free under your last line when a page grows" />
  <pref name="collapsePageEnds" type="bool" group="General"
      title="Hide empty page ends while scrolling (experimental)" description="Pages out of focus hide their empty end; the page you stop on opens to full size" />
  <pref name="collapsePageCue" type="int" group="General"
      enum="Expand button;Folded underneath;Turned-up corner;Wavy edge;Nothing" enumvals="4;1;2;3;0"
      title="Hidden page end marker" description="How a page with a hidden empty end looks" />
  <pref name="eraseOnImage" type="bool" group="General"
      title="Erase on pictures and PDFs" description="The eraser can cut into pictures and imported PDF pages" />
  <pref name="highlighterOpacity" type="int" group="General"
      enum="Light (65%);Medium (75%);Strong (85%);Nearly opaque (95%)" enumvals="65;75;85;95"
      title="Highlighter strength" description="How strongly highlighter colors the paper; it stays under ink and text" />
  <pref name="viewMode" type="int" group="General"
      enum="One page at a time;Up and down;Sideways"
      title="Scroll pages" description="How you move through a document" />

  <pref name="reflow" type="bool" group="Ruled Tools"
      title="Wrap words to next line" description="Inserting space on a ruled line pushes words onto the next line" />
  <pref name="insSpaceErase" type="bool" group="Ruled Tools"
      title="Delete ink when closing space" description="Ink in a gap you drag shut with ruled insert space is deleted" />
  <pref name="separatorEndsReflow" type="bool" group="Ruled Tools"
      title="Long line ends the page" description="A line drawn along a rule stops wrapping, insert space and Resize Handwriting below it" />
  <pref name="columnDetectMode" type="int" group="Ruled Tools"
      enum="None;Normal;Full page"
      title="Column detection" description="Tall strokes, like a divider, split lines into columns for ruled tools" />
  <pref name="minWordSep" type="float" min="0" max="4" step="0.1" group="Ruled Tools"
      title="Word gap" description="Smallest gap, as a share of line height, that counts as a space between words" />
  <pref name="blankYRuling" type="float" level="1" min="0" max="400" step="1" group="Ruled Tools"
      title="Line height on blank paper"
      description="Line spacing ruled tools assume on paper without lines" />

  <pref name="shapeCornerRadius" type="float" min="0" max="200" step="1" group="Shapes"
      title="Starting corner radius"
      description="Corner radius of a new shape with Rounded Corners on" />
  <pref name="shapeCurveTightness" type="float" min="0" max="1" step="0.05" group="Shapes"
      title="Starting curve roundness"
      description="0 is roundest; higher follows the points more closely" />
  <pref name="shapeSnapDelay" type="float" min="0" max="1.5" step="0.1" group="Shapes"
      title="Hold time for shapes"
      description="Seconds to hold the pen still at the end of a stroke before it becomes a shape; 0 turns this off" />
  <pref name="shapeSnapTriangle" type="bool" group="Shapes"
      title="Also triangles"
      description="A closed stroke with three corners becomes a triangle" />
  <pref name="shapeSnapPolyline" type="bool" group="Shapes"
      title="Also zigzags and corners"
      description="Strokes of straight pieces, like a root sign, become lines with exact corners" />
  <pref name="liftScratchOut" type="bool" group="Shapes"
      title="Scratch out without holding"
      description="Scribble back and forth over something and it is erased as soon as the pen lifts. Off: hold the pen still at the end to erase. Needs snap to shape after holding" />
  <pref name="liftScratchOutLevel" type="int" group="Shapes"
      enum="Off;Careful;Normal" enumvals="0;1;2"
      title="Scratch-out eagerness"
      description="When scratching out without holding: Careful needs a longer scratch-out and leaves more of your writing alone. Off turns scratch-out off, held or not" />
  <pref name="shapeAngleSnap" type="float" min="0" max="22" step="1" group="Shapes"
      title="Line straightening tolerance"
      description="Degrees a line may be off level, upright or diagonal and still snap onto it; 0 turns this off" />
  <pref name="shapeEditAfterDraw" type="bool" group="Shapes"
      title="Keep new shape selected"
      description="Shows its handles so you can adjust it right away" />

  <pref name="shapeDrawThrough" type="bool" group="Shapes"
      title="Shape tool draws past a selection"
      description="A press outside the selection deselects and starts the shape at once. Off: it only deselects" />

  <pref name="sRGB" type="bool" group="Advanced"
      title="Linear color interpolation (reopen)" description="sRGB-correct rendering" />
  <pref name="glRender" type="bool" group="Advanced"
      title="GPU rendering (reopen)" description="Use OpenGL for rendering" exclude="ios" />
  <pref name="savePicScaled" type="bool" group="Advanced"
      title="Shrink pasted pictures" description="Store pictures at the size they are shown" />
  <pref name="docFileExt" type="string" group="Advanced" exclude="ios"
      enum="svgz;svg;html"
      title="File format" description="Format new documents are saved in; svgz is smallest" />
  <!-- separate file type pref for iOS to exclude html -->
  <pref name="docFileExt" type="string" group="Advanced" exclude="desktop,android"
      enum="svgz;svg"
      title="File format" description="Format new documents are saved in; svgz is smallest" />
  <pref name="autoSaveInterval" type="int" min="0" max="3600" step="30" group="Advanced"
      title="Auto save interval (seconds)" description="Set to 0 to disable" />
  <pref name="screenDPI" type="int" min="0" max="1000" step="10" group="Advanced"
      title="Force screen DPI (reopen)" description="Set to 0 to use detected value" />
  <pref name="syncServer" type="string" group="Advanced"
      title="Whiteboard server" description="For real-time collaboration" />
  <pref name="showAdvPrefs" type="bool" level="1" group="Advanced" title="Show advanced preferences" description="" />
  <pref name="Config Edit" type="button" group="Advanced" />
  <pref name="Reset Prefs" type="button" group="Advanced" />
  <pref name="About Sumi" type="button" level="1" group="Advanced" />

</map>
)#";

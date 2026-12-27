#pragma once

#include "ugui/widgets.h"
#include "ulib/image.h"
#include "basics.h"
#include "cropshape.h"

// Screenshot of a page region and image editing (docs/agent/screenshot.md): select an area, then capture
//  what is in and around it - ink plus any PDF or scan image under it - as an image to copy or add to a
//  page; or open an image already in the document in the same dialog to crop it again.

class Page;

// what a capture includes; the paper itself never is - it belongs to the page copied from
// SHOT_KEEP_WHITE (only with SHOT_BACKGROUND) skips the white-to-alpha step, so the PDF page keeps its white
// SHOT_IMAGES: the <image> elements among the ink (a scan placed or converted onto the page), and nothing
//  else of it - no ink, no Paper Patch - for line detection
enum ScreenshotLayers { SHOT_RULING = 1, SHOT_BACKGROUND = 2, SHOT_INK = 4, SHOT_KEEP_WHITE = 8, SHOT_IMAGES = 16,
    SHOT_DEFAULT = SHOT_BACKGROUND | SHOT_INK };

// Renders `region` (page units) of `page` at `scale` pixels per unit, in the document's own colors
//  (never night mode), with white turned into transparency.  `layers`: ruling lines, the page's PDF or
//  scan image, and the ink.
Image renderPageRegion(Page* page, const Rect& region, Dim scale, int layers = SHOT_DEFAULT);
// Detect lines (an uneven Paper Patch, docs/agent/ruling-regions.md): the horizontal projection of what is
//  behind `region` - the page's scan or PDF image and images among the ink, never ink or patches - in the
//  region's own frame (so a tilted patch projects along its own lines), inside its outline.  Rows are
//  `rowStep` local units apart from the outline's top in affine local y, returned in `localTopOut`; each is
//  the mean darkness (0 white .. 1 black).  Empty when nothing could be rendered.
struct RulingRegionParams;
std::vector<float> regionBackgroundProfile(Page* page, const RulingRegionParams& region, Dim rowStep, Dim* localTopOut);
// pixels per page unit for a region: ~300 dpi, reduced so the longer side stays within a sane size
Dim screenshotScale(const Rect& region);
// Color-to-alpha against white: every pixel becomes the most transparent color that, over white, looks
//  exactly as it did.  Paper disappears, ink keeps its look on white, and anti-aliased edges stay clean
//  on any other paper.  Exposed for the standalone test.
void whiteToAlpha(unsigned char* rgba, int w, int h);
// The reverse for an image that leaves the app (Share): `src` on `paper`, opaque.  Transparent, dark ink vanished
//  on the dark background of a chat or a viewer
Image onPaper(const Image& src, Color paper);
// The part of `src` inside `shape`: cropped to the shape's pixel bounds (returned in `pixelBounds`, in
//  src's pixels) and, unless the shape is a plain rectangle, transparent outside it (then always PNG).
//  A plain rectangle keeps the source's encoding, so a cropped photo stays a JPEG.
Image cropToShape(const Image& src, const CropShape& shape, Rect* pixelBounds);

// The crop dialog's rules, shared by ImageCropDialog and the Qt host's QML dialog (qt-spike.md "Crop dialog"):
// where a screenshot's crop starts: the selection (initialCrop, capture pixels), or the whole capture when
//  that is missing or smaller than MIN_CROP_PX
CropShape screenshotStartShape(const Rect& initialCrop, int w, int h);
// an image edit's start: its current shape, or the whole image when that encloses nothing
CropShape editStartShape(const CropShape& current, int w, int h);
// the rectangle the dialog's Rectangle shape starts from: the shape's own, or a polygon's bounds (so
//  switching to the rectangle keeps what was traced), else the whole image
Rect cropStartRect(const CropShape& initial, int w, int h);
// the shape as accepted: a rectangle snapped out to whole pixels, so the result is exactly the pixels under it
CropShape acceptedCropShape(const CropShape& shape);
// a rectangle corner may not come closer than this to the opposite edges (pixels of the image)
extern const int CROP_MIN_PX;

// Edited images keep their original pixels so a later edit can uncrop (screenshot.md, "Original pixels"):
//  IMAGE_CROP_ATTR holds the CropShape (in the original's pixels), IMAGE_ORIG_ATTR the original as a data
//  URI.  Both go when an edit returns the image to the whole original.
extern const char* IMAGE_CROP_ATTR;
extern const char* IMAGE_ORIG_ATTR;
class SvgImage;
// Sets both attributes on `node` (or removes them when `shape` is the whole original).  `origDataUri`: the
//  original's attribute as already stored, reused as is so a re-edit does not re-encode it; else the
//  original's encoded bytes are written (its file bytes when it has them, so a JPEG is not recompressed).
void setImageOriginal(SvgImage* node, const Image& original, const CropShape& shape, const char* origDataUri = NULL);
// the original pixels and the shape of an image edited before; false for any other image
bool getImageOriginal(const SvgImage* node, Image* original, CropShape* shape);

class ImageCropWidget;
class Slider;

// The image, centered, with handles for the crop shape: a rectangle with a handle on each corner (free
//  aspect), or a polygon of points the user places, either one with rounded corners.  The shape bar below
//  the image (a floating bar, ui-floating-bar.md) switches between them and sets the radius.
//  As a screenshot it offers checkboxes for what to include and Copy / Add to page; editing an image it
//  offers Apply.
class ImageCropDialog : public PopupDialog
{
public:
  enum Choice { CHOICE_NONE, CHOICE_COPY, CHOICE_ADD, CHOICE_SHARE, CHOICE_APPLY };
  // renders the region with the given ScreenshotLayers; called again whenever a checkbox changes, always
  //  at the same size, so the crop carries over
  typedef std::function<Image(int layers)> RenderFn;

  // a screenshot: hasBackground offers the keep-white option; initialCrop (pixels of the render) is where
  //  the crop starts - the selection, inside a capture taken wider so the crop can grow
  ImageCropDialog(RenderFn render, bool hasBackground, const Rect& initialCrop);
  // editing an image: its original pixels and the shape it is cropped to now
  ImageCropDialog(Image original, const CropShape& initial);

  // meaningful once finished with ACCEPTED
  CropShape cropShape() const;
  Image takeCropped(Rect* pixelBounds) const { return cropToShape(source, cropShape(), pixelBounds); }
  const Image& sourceImage() const { return source; }

  Choice choice = CHOICE_NONE;

private:
  void build(bool screenshot, bool hasBackground, const CropShape& initial);
  Widget* createShapeBar();
  void shapeChanged();
  void rerender();

  RenderFn renderFn;
  Image source;
  ImageCropWidget* cropWidget = NULL;
  CheckBox* cbRuling = NULL;
  CheckBox* cbBackground = NULL;
  CheckBox* cbInk = NULL;
  CheckBox* cbKeepWhite = NULL;
  std::vector<Button*> acceptButtons;
  Button* rectBtn = NULL;
  Button* polyBtn = NULL;
  Button* removePointBtn = NULL;
  Slider* radiusSlider = NULL;
  SvgText* hintText = NULL;
};

// the dialog's and its shape bar's rules (theme variables only), added to the app stylesheet
extern const char* imageCropStylesheet;

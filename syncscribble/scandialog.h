#pragma once

#include <functional>
#include <vector>
#include "ugui/widgets.h"
#include "ulib/image.h"
#include "ulib/imageenhance.h"

// Turning photos of pages into scans: adjust the four corners, pick a filter, flatten - for as many pages
//  as the user photographs.  Each finished page waits in the dialog (the review grid) until the user
//  confirms the whole set; only then does the caller add them, so a discarded or redone page never
//  reaches the document or its undo history.
// Corners and filter are two steps rather than one screen, because cropping wants the whole photo as
//  large as possible while choosing a filter wants to show the flattened result.
// The dialog only produces Images; whether they become floating elements or new pages is the caller's
//  decision (see ScribbleApp::scanDocument).

class ScanCornerWidget;
class ScanPreviewWidget;

// one page waiting in the dialog, with everything needed to redo it
struct PendingScan
{
  // the photo, kept JPEG-encoded while it waits (a few MB rather than ~48 MB raw for 12 MP) and decoded
  //  again only if its corners are reopened
  Image::EncodeBuff photoJpeg;
  Point quad[4];
  real edgeBend[4] = {0, 0, 0, 0};  // curved sides (imagewarp.h), kept so reopened corners keep them
  real edgeShift[4] = {0, 0, 0, 0};
  int filter = 0;
  PaperColor paperColor;  // what it was rendered with: the set's pick at the time, or automatic
  int quarterTurns = 0;
  bool fromCamera = false;  // taken by the camera, not imported from a file or the photo library
  Image result{0, 0};  // flattened and filtered at output size: what gets inserted
  Image thumbnail{0, 0};
};

// The scan set without widgets: the photo being edited with its corners, filter and rotation, and the pages
//  waiting.  The ugui ScanDialog drives it, and so does the Qt host's QML dialog (qthost.cpp,
//  docs/agent/qt-spike.md "Document scanning"), so flattening, enhancing and the pending set are one code path.
class ScanModel
{
public:
  // a new photo for the set: the detected page outline (or an inset rectangle), no rotation; the filter
  //  carries over from the previous page - a set is nearly always one kind of paper
  //  fromCamera: where it came from, which the review screen needs (Retake reopens the camera, an import's
  //  button is Back); kept with the page it becomes
  bool setPhoto(Image photo, bool fromCamera = false);
  bool hasPhoto() const { return !source.isNull() && source.width > 0 && source.height > 0; }
  // flattened, enhanced and rotated; fast skips supersampling and the thread pool (a preview)
  Image render(int maxDimension, bool fast) const;
  Image renderPreview() const;
  // flattens the photo at output size and files it under pending: in place of the page it reopened, or
  //  after the others; the photo is released
  bool commitCurrent();
  // reopens a pending page's corners from its original photo
  bool editPending(int index);
  // Back from the corners: the photo is dropped, a reopened page keeps what it had
  void dropPhoto();
  // Retake: the photo is dropped, and a reopened page is replaced by the next photo's result
  void retake();
  // redoes a pending page from its photo with another filter / paper color / rotation; only while no photo
  //  is being edited
  bool restyle(int index, int newFilter, int newQuarterTurns, const PaperColor& newPaperColor);
  // the pipette: the paper's color around (x, y) on the photo being edited (photo pixels) becomes the set's
  //  paper color.  False with no photo or off it
  bool pickPaper(real x, real y);
  // what pickPaper would pick there, without picking it (the pipette's loupe); picked = false off the photo
  PaperColor samplePaper(real x, real y) const;
  // the half width of the square sampled, in photo pixels
  int paperSampleRadius() const;
  static bool samePaperColor(const PaperColor& a, const PaperColor& b);
  // drops the pending pages whose entry in `selected` is set
  void discard(const std::vector<char>& selected);
  // the pages in order, leaving the set empty
  std::vector<Image> takeResults();

  Image source{0, 0};  // the photo being edited; null while only the grid is shown
  Point quad[4];
  // how far each side bows out (+) or in (-), top, right, bottom, left; 0 is straight, which is exactly the
  //  plain perspective flattening (imagewarp.h "curved sides", document-scanning.md "Curved pages")
  real edgeBend[4] = {0, 0, 0, 0};
  // where along each side its handle (the curve's peak) sits: 0 the middle, up to +-MAX_EDGE_SHIFT
  real edgeShift[4] = {0, 0, 0, 0};
  int filter = SCAN_COLOR;
  // the set's paper color, picked with the pipette (picked = false: automatic).  Like the filter it is the
  //  set's - one notebook is one paper - and only its tint is used, so the next photo's lighting does not matter
  PaperColor paperColor;
  int quarterTurns = 0;
  bool fromCamera = false;  // of the photo being edited
  int editIndex = -1;  // the pending scan being redone, -1 for a new photo
  int replaceIndex = -1;  // Retake on a reopened page: the pending scan the next new photo replaces
  bool gridShown = false;  // once the set has been seen as a grid, finishing a page returns to it
  std::vector<PendingScan> pending;
};

class ScanDialog : public PopupDialog
{
public:
  explicit ScanDialog(Image photo);

  // another photo for the set, from Add More's capture; opens its corner step
  void addPhoto(Image photo);
  // Add More: the caller fetches another photo (camera, picker) and hands it to addPhoto() - possibly
  //  later, since the mobile pickers are asynchronous; the dialog stays open meanwhile
  std::function<void()> onAddMore;

  // the pages in order - only meaningful once the dialog has finished with ACCEPTED
  std::vector<Image> takeResults();

  // the review grid's CSS, added to the window stylesheet by createStylesheet() (resources.cpp)
  static const char* stylesheet;

private:
  enum Step { CORNERS, FILTER, GRID };
  void showStep(Step newStep);
  void updatePreview();
  bool commitCurrent();
  void finishCurrent();
  void editPending(int index);
  void discardSelected();
  void addMore();
  void rebuildGrid();
  void updateGridBar();
  int selectedCount() const;

  ScanModel model;
  std::vector<Button*> gridCells;
  std::vector<char> cellSelected;

  ScanCornerWidget* cornerWidget;
  ScanPreviewWidget* previewWidget;
  Widget* gridPanel;
  Widget* gridView;
  SvgText* gridCountText;
  Button* editCornersBtn;
  Button* discardBtn;
  ComboBox* comboFilter;
  Button* rotateBtn;
  Button* backBtn;
  Button* nextBtn;
  Button* addMoreBtn;
  Step step = CORNERS;
};

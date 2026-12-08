#pragma once

#include "ugui/widgets.h"
#include "touchwidgets.h"
#include "document.h"

class ScribbleDoc;
class TextEdit;
class ColorEditBox;

// What Create Link starts from and what its OK does, without any widget: the ugui LinkDialog and the Qt
//  host's QML dialog (docs/agent/qt-spike.md "Create Link") both hold one, so a link made in either is the
//  same link.  See docs/agent/links.md for the href formats and why they are what they are.
struct LinkModel
{
  enum TargetType { TARGET_OUTLINE = 0, TARGET_PAGE = 1, TARGET_URL = 2 };

  // reads the selection's link (if it is one), this document's outline and the other open tabs
  LinkModel(ScribbleDoc* sd);
  // path "" is this document; false (after a message box) if the document could not be read.  Sets
  //  targetDoc, targetPage (clamped) and targetPageCount, and lists a new document in docChoices
  bool setTargetDoc(const std::string& path, int pagenum = 0);
  // OK: makes the link (one undo step) and remembers the colour as linkColor; false if there is nothing to
  //  link to, and the dialog stays open.  An unchanged OK on an existing link keeps its href exactly.
  bool apply(Color color, int type, int outlineIdx, const std::string& doc, int pagenum, const std::string& href);

  ScribbleDoc* scribbleDoc;
  std::vector<OutlineEntry> outline;
  // documents a page link can point into: "" for this one, then the other open tabs' files, then any picked
  std::vector<std::string> docChoices;
  // the dialog's starting state
  Color color;
  int type = TARGET_PAGE;
  int outlineIndex = 0;
  std::string targetDoc;  // "" = this document
  int targetPage = 0;
  int targetPageCount = 0;
  std::string url;

private:
  void parseHref(const char* href);
  std::string thisDocPath() const;

  // the link being edited, and what the dialog made of it: OK without a change keeps it as it was, so
  //  e.g. a link to an old bookmark is not turned into a link to the top of its page
  std::string origHref;
  int origType = TARGET_URL, origOutline = -1, origPage = -1;
  std::string origDoc;
};

// Create Link: what a link points at is chosen by type - an outline entry of this document, any page of
//  any document, or a URL.
class LinkDialog : public PopupDialog
{
public:
  LinkDialog(ScribbleDoc* sd);
  void accept();

private:
  void setType(int type);
  // path "" is this document; returns false if the document could not be read
  bool setTargetDoc(const std::string& path, int pagenum = 0);
  void showTargetDoc();

  LinkModel model;
  ColorEditBox* penColorPicker;
  ComboBox* typeCombo;
  Widget* outlineRow;
  ComboBox* outlineCombo = NULL;
  Widget* docRow;
  ComboBox* docCombo;
  Widget* pageRow;
  SpinBox* pageSpin;
  Widget* pageCountLabel;
  Widget* urlRow;
  TextEdit* hrefEdit;

  // the path of each docCombo item, in order: "" for this document, OTHER_DOC for "Other Document..."
  std::vector<std::string> docChoices;
  int docComboIndex = 0;  // to restore the combo when "Other Document..." is chosen
  // the file picker may answer after the dialog is gone
  std::shared_ptr<bool> aliveToken = std::make_shared<bool>(true);
};

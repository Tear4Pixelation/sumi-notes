#pragma once

// The core's own way into the Qt host (QT_HOST builds only): calls that carry core types, so unlike
//  qthost_api.h this header is never included by the Qt side.

#include "scribblearea.h"
#include "camera.h"

namespace SumiHost {

// The crop dialog (docs/agent/qt-spike.md "Crop dialog"), opened where the ugui ImageCropDialog would be:
//  the core's half of the flow is done (prepareScreenshot / prepareImageEdit), the QML dialog shows the
//  pixels, and its accept calls finishScreenshot / applyImageEdit on `area`, as ImageCropDialog's does.
void openScreenshotCrop(ScribbleArea* area, const ScribbleArea::ScreenshotCapture& capture);
void openImageEditCrop(ScribbleArea* area, ScribbleArea::ImageEditRequest&& request);

// Create Link (qt-spike.md "Create Link"), opened where ugui opens LinkDialog: a LinkModel for `doc`, shown by
//  the QML dialog, whose accept calls LinkModel::apply as LinkDialog's OK does
void openLinkDialog(ScribbleDoc* doc);

// Document scanning (qt-spike.md "Document scanning"), where ScribbleApp::finishScan opens the ugui ScanDialog:
//  the first photo opens a scan session (a ScanModel) that the QML dialog shows, a photo arriving while one is
//  open (Add More) joins it.  The QML Done inserts the set the way finishScan does after its dialog.
void receiveScanPhoto(Image photo, bool asPage, bool fromCamera);
// where captureScan opens the ugui CameraDialog: the core's Camera backend, its frames shown by QML; Capture
//  hands the frame to ScribbleApp::finishScan, Choose File runs pickImage
void openCamera(std::vector<CameraInfo> cameras);

// Haptics (qt-spike.md "Haptic feedback"): the core calls this once per transition into a snapped state (a
//  recognized shape, a 45 degree angle snap); the host reads the running count (hapticTicks) and ticks when it grew
void hapticTick();

}  // namespace SumiHost

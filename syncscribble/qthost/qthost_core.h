#pragma once

// The core's own way into the Qt host (QT_HOST builds only): calls that carry core types, so unlike
//  qthost_api.h this header is never included by the Qt side.

#include "scribblearea.h"

namespace SumiHost {

// The crop dialog (docs/agent/qt-spike.md "Crop dialog"), opened where the ugui ImageCropDialog would be:
//  the core's half of the flow is done (prepareScreenshot / prepareImageEdit), the QML dialog shows the
//  pixels, and its accept calls finishScreenshot / applyImageEdit on `area`, as ImageCropDialog's does.
void openScreenshotCrop(ScribbleArea* area, const ScribbleArea::ScreenshotCapture& capture);
void openImageEditCrop(ScribbleArea* area, ScribbleArea::ImageEditRequest&& request);

// Create Link (qt-spike.md "Create Link"), opened where ugui opens LinkDialog: a LinkModel for `doc`, shown by
//  the QML dialog, whose accept calls LinkModel::apply as LinkDialog's OK does
void openLinkDialog(ScribbleDoc* doc);

}  // namespace SumiHost

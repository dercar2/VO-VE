#pragma once

class QDialog;

namespace vove::ui {

class ZoomPreview;

class RenameInteractionGuard final {
  public:
    // Install once before show(). The dialog owns the guard; its first close/hide releases it.
    static void install(QDialog &dialog, ZoomPreview &canvas);
};

} // namespace vove::ui

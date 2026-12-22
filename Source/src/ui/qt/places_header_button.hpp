#pragma once

#include <QToolButton>
#include <QVariantAnimation>

namespace vove::ui {

enum class AppTheme : int;

class PlacesHeaderButton final : public QToolButton {
  public:
    enum class Glyph { add_favorite, copy_address, new_window };

    PlacesHeaderButton(Glyph glyph, QWidget *parent);
    void set_theme(AppTheme theme);

  protected:
    void paintEvent(QPaintEvent *) override;

  private:
    Glyph glyph_;
    AppTheme theme_{};
    QVariantAnimation feedback_;
};

} // namespace vove::ui

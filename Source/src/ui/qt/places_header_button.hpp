#pragma once

#include <QToolButton>

namespace vove::ui {

class PlacesHeaderButton final : public QToolButton {
  public:
    enum class Glyph { add_favorite, copy_address };

    PlacesHeaderButton(Glyph glyph, QWidget *parent);

  protected:
    void paintEvent(QPaintEvent *) override;

  private:
    Glyph glyph_;
};

} // namespace vove::ui

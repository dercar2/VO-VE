#include "theme_switch.hpp"

#include <QButtonGroup>
#include <QCoreApplication>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QTransform>
#include <QWidget>

#include <algorithm>
#include <array>

namespace vove::ui {
namespace {

// Original swatch shape and fill colors from design/theme-connector.ai.
constexpr qreal stroke = 1.417;
constexpr qreal swatch_height = 16.0;
constexpr qreal gap_to_diameter = 1.0 / 3.0;

const QPainterPath &swatch_path() {
    static const auto path = [] {
        QPainterPath result;
        result.moveTo(0, 0);
        result.cubicTo(-5, 0, -9.053, 4.053, -9.053, 9.053);
        result.lineTo(-9.053, 9.222);
        result.cubicTo(-9.053, 14.222, -5, 18.275, 0, 18.275);
        result.cubicTo(5, 18.275, 9.053, 14.222, 9.053, 9.222);
        result.lineTo(9.053, 9.053);
        result.cubicTo(9.053, 4.053, 5, 0, 0, 0);
        result.closeSubpath();
        return result;
    }();
    return path;
}

class SwatchButton final : public QToolButton {
  public:
    explicit SwatchButton(QWidget *parent) : QToolButton(parent) {
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        // The parent paints the artwork. Only keyboard focus is an overlay.
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(palette().color(QPalette::WindowText), 1, Qt::DotLine));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(QRectF(rect()).adjusted(4, 4, -4, -4));
        }
    }
};

class ThemeSwitch final : public QWidget {
  public:
    ThemeSwitch(QButtonGroup *buttons, QWidget *parent) : QWidget(parent), buttons_(buttons) {
        setObjectName(QStringLiteral("themeSwitch"));
        setFixedSize(84, 18);
        setLayoutDirection(Qt::LeftToRight);
        buttons_->setExclusive(true);
        const std::array names{"themeWhite", "themeVanilla", "themeBlue", "themeDarkGray"};
        // Preserve translation-pack identities; the shell applies the branded names afterward.
        const std::array labels{QCoreApplication::translate("MainWindow", "White theme"),
                                QCoreApplication::translate("MainWindow", "Vanilla theme"),
                                QCoreApplication::translate("MainWindow", "Blue theme"),
                                QCoreApplication::translate("MainWindow", "Dark gray theme")};
        for (int index = 0; index < static_cast<int>(names.size()); ++index) {
            auto *button = new SwatchButton(this);
            button->setObjectName(QString::fromLatin1(names[static_cast<std::size_t>(index)]));
            button->setToolTip(labels[static_cast<std::size_t>(index)]);
            button->setAccessibleName(labels[static_cast<std::size_t>(index)]);
            const auto bounds = swatch_path().boundingRect().adjusted(-stroke / 2, -stroke / 2,
                                                                      stroke / 2, stroke / 2);
            button->setGeometry(swatch_transform(index).mapRect(bounds).toAlignedRect());
            buttons_->addButton(button, index);
        }
        connect(buttons_, &QButtonGroup::idToggled, this, [this] { update(); });
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        const auto selected = std::clamp(buttons_->checkedId(), 0, 3);
        const auto vanilla = QColor::fromRgbF(0.945F, 0.894F, 0.733F);
        const auto blue = QColor::fromRgbF(0.129F, 0.22F, 0.251F);
        const std::array fills{QColor(242, 242, 242), vanilla, blue, QColor(51, 51, 51)};
        const auto light_fill_outline = QColor(112, 112, 112);
        const auto dark_fill_outline = QColor(145, 145, 145);
        const std::array outlines{light_fill_outline, light_fill_outline,
                                  dark_fill_outline, dark_fill_outline};
        const auto orange = QColor::fromRgbF(1, 0.498F, 0);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        for (int index = 0; index < static_cast<int>(fills.size()); ++index) {
            const auto swatch = static_cast<std::size_t>(index);
            painter.setTransform(swatch_transform(index));
            painter.setBrush(fills[swatch]);
            painter.setPen(QPen(index == selected ? orange : outlines[swatch], stroke));
            painter.drawPath(swatch_path());
        }
    }

  private:
    QTransform swatch_transform(const int index) const {
        const auto bounds = swatch_path().boundingRect();
        const auto scale = swatch_height / (bounds.height() + stroke);
        const auto step = (bounds.width() + stroke) * (1.0 + gap_to_diameter);
        QTransform transform;
        transform.translate(width() / 2.0, height() / 2.0);
        transform.scale(scale, -scale);
        transform.translate((index - 1.5) * step, -bounds.center().y());
        return transform;
    }

    QButtonGroup *buttons_;
};

} // namespace

QWidget *create_theme_switch(QButtonGroup *buttons, QWidget *parent) {
    return new ThemeSwitch(buttons, parent);
}

} // namespace vove::ui

#include "macos_dock_icon.hpp"

#include <QDir>

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    const QImage artwork(QString::fromUtf8(argv[1]));
    const QDir output(QString::fromUtf8(argv[2]));
    for (const int side : {16, 32, 128, 256, 512}) {
        for (const int scale : {1, 2}) {
            const auto name = QStringLiteral("icon_%1x%1%2.png").arg(side).arg(
                scale == 2 ? QStringLiteral("@2x") : QString{});
            const auto icon = vove::ui::macos_dock_image(artwork, side * scale);
            if (icon.isNull() || !icon.save(output.filePath(name), "PNG")) return 1;
        }
    }
    return 0;
}

#pragma once

#include <QCoreApplication>
#include <QFileInfo>

namespace vove::worker {

inline bool configure_macos_qt_plugins(const char *executable) {
    // The launcher supplies the absolute program name. Discovering it again
    // through CFBundle can fail in a worker without general metadata access.
    const QFileInfo program(QString::fromLocal8Bit(executable));
    if (!program.isAbsolute()) return false;
    const auto bin = program.absolutePath();
    if (bin.endsWith(QStringLiteral("/Contents/MacOS"))) {
        QCoreApplication::setLibraryPaths({bin.chopped(6) + QStringLiteral("/PlugIns")});
        return true;
    }
#ifdef VOVE_MAC_QT_SDK
    QCoreApplication::setLibraryPaths({QStringLiteral(VOVE_MAC_QT_SDK "/plugins")});
    return true;
#else
    return false;
#endif
}

} // namespace vove::worker

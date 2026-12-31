#include "raster_executor.hpp"

#include <QCoreApplication>
#ifdef Q_OS_MACOS
#include "macos_qt_plugins.hpp"
#endif

int main(int argc, char **argv) try {
    using namespace vove::worker;
    QCoreApplication application(argc, argv);
#ifdef _WIN32
    QCoreApplication::setLibraryPaths({QCoreApplication::applicationDirPath()});
#elif defined(Q_OS_MACOS)
    if (!configure_macos_qt_plugins(argv[0])) return static_cast<int>(RuntimeExitCode::io_error);
#endif
    return run_production_worker(
        kRasterWorkerBuildId, capability_bit(Capability::read_only_profile_token) |
                                  capability_bit(Capability::raster_handler),
        execute_raster_job_native, execute_gif_animation_native);
} catch (...) {
    return static_cast<int>(vove::worker::RuntimeExitCode::io_error);
}

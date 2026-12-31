#include "cdr_executor.hpp"
#ifdef __APPLE__
#include "macos_qt_plugins.hpp"
#endif

int main([[maybe_unused]] int argc, [[maybe_unused]] char **argv) try {
    using namespace vove::worker;
#ifdef __APPLE__
    QCoreApplication application(argc, argv);
    if (!configure_macos_qt_plugins(argv[0])) return static_cast<int>(RuntimeExitCode::io_error);
#endif
    return run_production_worker(kCdrWorkerBuildId, capability_bit(Capability::cdr_handler),
                                 execute_cdr_job_native);
} catch (...) {
    return static_cast<int>(vove::worker::RuntimeExitCode::io_error);
}

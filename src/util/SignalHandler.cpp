#include "util/SignalHandler.hpp"

#include <csignal>

namespace uvc::util {
namespace {

std::atomic_bool* g_stopRequested = nullptr;

void handleStopSignal(int) {
    if (g_stopRequested != nullptr) {
        g_stopRequested->store(true);
    }
}

}  // namespace

void installSignalHandlers(std::atomic_bool& stopRequested) {
    g_stopRequested = &stopRequested;
    std::signal(SIGTERM, handleStopSignal);
    std::signal(SIGINT, handleStopSignal);
}

}  // namespace uvc::util

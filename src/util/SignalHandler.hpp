#pragma once

#include <atomic>

namespace uvc::util {

void installSignalHandlers(std::atomic_bool& stopRequested);

}  // namespace uvc::util

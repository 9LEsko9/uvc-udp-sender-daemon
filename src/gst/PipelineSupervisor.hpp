#pragma once

#include "config/Config.hpp"
#include "gst/PipelineProfile.hpp"
#include "log/Logger.hpp"

#include <atomic>
#include <string>

namespace uvc::gst {

enum class ProfileRunResult {
    StartupFailed,
    RuntimeError,
    EOS,
    VideoStall,
    StoppedBySignal,
};

std::string profileRunResultName(ProfileRunResult result);

class PipelineSupervisor {
public:
    PipelineSupervisor(const uvc::config::Config& config, std::atomic_bool& stopRequested, const uvc::log::Logger& logger);

    ProfileRunResult runProfile(const PipelineProfile& profile, const std::string& pipelineDescription);

private:
    const uvc::config::Config& config_;
    std::atomic_bool& stop_requested_;
    const uvc::log::Logger& logger_;
};

}  // namespace uvc::gst

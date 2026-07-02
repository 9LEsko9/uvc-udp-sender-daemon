#pragma once

#include "app/AppState.hpp"
#include "config/Config.hpp"
#include "gst/PipelineProfile.hpp"
#include "gst/PipelineSupervisor.hpp"
#include "log/Logger.hpp"

#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace uvc::app {

bool isValidTransition(AppState from, AppState to);
std::vector<uvc::gst::PipelineProfile> remainingProfilesAfterStartupFailure(uvc::gst::PipelineProfileKind failedProfile);
bool shouldRecover(uvc::gst::ProfileRunResult result);
bool shouldStop(uvc::gst::ProfileRunResult result);
bool retryForever(const uvc::config::Config& config);

struct PipelinePrintResult {
    bool ok{true};
    std::string output;
    std::vector<std::string> errors;
};

PipelinePrintResult buildPrintablePipelineProfiles(const uvc::config::Config& config);
PipelinePrintResult buildPrintablePipelineProfiles(const uvc::config::Config& config, const std::filesystem::path& sysRoot);
uvc::config::Config resolveAutoDevices(const uvc::config::Config& config, const std::filesystem::path& sysRoot);

class App {
public:
    App(uvc::config::Config config, std::atomic_bool& stopRequested, uvc::log::Logger logger = {});

    int run();

private:
    void transitionTo(AppState next);

    uvc::config::Config config_;
    std::atomic_bool& stop_requested_;
    uvc::log::Logger logger_;
    AppState state_{AppState::NotInitialized};
};

}  // namespace uvc::app

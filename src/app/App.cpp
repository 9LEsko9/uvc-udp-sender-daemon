#include "app/App.hpp"

#include "gst/PipelineDescriptionBuilder.hpp"
#include "gst/PipelineValidator.hpp"

#if UVC_SENDER_HAVE_GSTREAMER
#include <gst/gst.h>
#endif

#include <algorithm>
#include <chrono>
#include <sstream>
#include <thread>
#include <utility>

namespace uvc::app {
namespace {

void appendErrors(std::vector<std::string>& target, const std::vector<std::string>& source) {
    target.insert(target.end(), source.begin(), source.end());
}

void sleepWithStop(std::atomic_bool& stopRequested, int milliseconds) {
    int remaining = milliseconds;
    while (remaining > 0 && !stopRequested.load()) {
        const int step = std::min(remaining, 100);
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
        remaining -= step;
    }
}

}  // namespace

bool isValidTransition(AppState from, AppState to) {
    switch (from) {
        case AppState::NotInitialized:
            return to == AppState::Initializing;
        case AppState::Initializing:
            return to == AppState::DiscoveringDevices || to == AppState::FatalError;
        case AppState::DiscoveringDevices:
            return to == AppState::BuildingPipeline || to == AppState::Recovering;
        case AppState::BuildingPipeline:
            return to == AppState::StartingPipeline || to == AppState::Recovering || to == AppState::FatalError;
        case AppState::StartingPipeline:
            return to == AppState::Running || to == AppState::BuildingPipeline || to == AppState::Recovering;
        case AppState::Running:
            return to == AppState::Recovering || to == AppState::Stopping;
        case AppState::Recovering:
            return to == AppState::DiscoveringDevices || to == AppState::Stopping;
        case AppState::Stopping:
        case AppState::FatalError:
            return false;
    }
    return false;
}

std::vector<uvc::gst::PipelineProfile> remainingProfilesAfterStartupFailure(uvc::gst::PipelineProfileKind failedProfile) {
    const auto profiles = uvc::gst::defaultProfileOrder();
    const auto failed = std::find_if(profiles.begin(), profiles.end(), [failedProfile](const auto& profile) {
        return profile.kind == failedProfile;
    });
    if (failed == profiles.end()) {
        return profiles;
    }
    return std::vector<uvc::gst::PipelineProfile>(failed + 1, profiles.end());
}

bool shouldRecover(uvc::gst::ProfileRunResult result) {
    switch (result) {
        case uvc::gst::ProfileRunResult::StartupFailed:
        case uvc::gst::ProfileRunResult::RuntimeError:
        case uvc::gst::ProfileRunResult::EOS:
        case uvc::gst::ProfileRunResult::VideoStall:
            return true;
        case uvc::gst::ProfileRunResult::StoppedBySignal:
            return false;
    }
    return false;
}

bool shouldStop(uvc::gst::ProfileRunResult result) {
    return result == uvc::gst::ProfileRunResult::StoppedBySignal;
}

bool retryForever(const uvc::config::Config& config) {
    return config.daemon.restart_forever;
}

PipelinePrintResult buildPrintablePipelineProfiles(const uvc::config::Config& config) {
    PipelinePrintResult result;
    std::ostringstream output;
    for (const auto& profile : uvc::gst::defaultProfileOrder()) {
        const auto pipeline = uvc::gst::buildPipelineDescription(config, profile);
        const auto validation = uvc::gst::validatePipelineString(pipeline);
        if (!validation.ok) {
            result.ok = false;
            appendErrors(result.errors, validation.errors);
        }
        output << "profile=" << uvc::gst::profileName(profile.kind) << '\n';
        output << pipeline << "\n\n";
    }
    result.output = output.str();
    return result;
}

App::App(uvc::config::Config config, std::atomic_bool& stopRequested, uvc::log::Logger logger)
    : config_(std::move(config)), stop_requested_(stopRequested), logger_(std::move(logger)) {}

void App::transitionTo(AppState next) {
    if (config_.logging.print_state_transitions) {
        logger_.log(uvc::log::Level::Info, toString(state_), "state transition", {{"next", toString(next)}});
    }
    state_ = next;
}

int App::run() {
    transitionTo(AppState::Initializing);
    const auto configValidation = uvc::config::validateConfig(config_);
    if (!configValidation.ok) {
        for (const auto& error : configValidation.errors) {
            logger_.log(uvc::log::Level::Error, toString(AppState::FatalError), error);
        }
        transitionTo(AppState::FatalError);
        return 1;
    }

#if UVC_SENDER_HAVE_GSTREAMER
    gst_init(nullptr, nullptr);
    logger_.log(uvc::log::Level::Info, toString(AppState::Initializing), "GStreamer initialized");
#else
    logger_.log(uvc::log::Level::Warning, toString(AppState::Initializing), "GStreamer support is unavailable in this build");
#endif
    logger_.log(
        uvc::log::Level::Info,
        toString(AppState::Initializing),
        "Config loaded",
        {
            {"strict_passthrough", "true"},
            {"stream_mode", config_.stream.mode},
            {"listen_host", config_.stream.listen_host},
            {"port", std::to_string(config_.stream.port)},
        });

    while (!stop_requested_.load()) {
        transitionTo(AppState::DiscoveringDevices);
        bool terminalRuntimeFailure = false;

        const auto profiles = uvc::gst::defaultProfileOrder();
        for (std::size_t index = 0; index < profiles.size() && !stop_requested_.load(); ++index) {
            const auto& profile = profiles[index];
            transitionTo(AppState::BuildingPipeline);
            const auto pipeline = uvc::gst::buildPipelineDescription(config_, profile);
            if (config_.logging.print_pipeline) {
                logger_.log(
                    uvc::log::Level::Info,
                    toString(AppState::BuildingPipeline),
                    "Generated pipeline",
                    {{"profile", uvc::gst::profileName(profile.kind)}, {"pipeline", pipeline}});
            }

            const auto stringValidation = uvc::gst::validatePipelineString(pipeline);
            if (!stringValidation.ok) {
                logger_.log(
                    uvc::log::Level::Error,
                    toString(AppState::BuildingPipeline),
                    stringValidation.errors.empty() ? "pipeline string validation failed" : stringValidation.errors.front(),
                    {{"profile", uvc::gst::profileName(profile.kind)}});
                continue;
            }

            transitionTo(AppState::StartingPipeline);
            uvc::gst::PipelineSupervisor supervisor(config_, stop_requested_, logger_, [this] {
                if (state_ == AppState::StartingPipeline) {
                    transitionTo(AppState::Running);
                }
            });
            const auto result = supervisor.runProfile(profile, pipeline);

            if (shouldStop(result)) {
                transitionTo(AppState::Stopping);
                logger_.log(uvc::log::Level::Info, toString(AppState::Stopping), "Clean shutdown requested");
                return 0;
            }

            logger_.log(
                result == uvc::gst::ProfileRunResult::StartupFailed ? uvc::log::Level::Warning : uvc::log::Level::Error,
                toString(state_),
                "Profile ended",
                {{"profile", uvc::gst::profileName(profile.kind)}, {"result", uvc::gst::profileRunResultName(result)}});

            if (result == uvc::gst::ProfileRunResult::StartupFailed) {
                if (profile.include_audio && index + 1 < profiles.size() && !profiles[index + 1].include_audio) {
                    logger_.log(
                        uvc::log::Level::Warning,
                        toString(AppState::BuildingPipeline),
                        "Audio profile failed, trying video-only fallback",
                        {{"profile", uvc::gst::profileName(profile.kind)}});
                }
                continue;
            }

            terminalRuntimeFailure = shouldRecover(result);
            break;
        }

        if (stop_requested_.load()) {
            break;
        }

        transitionTo(AppState::Recovering);
        logger_.log(
            terminalRuntimeFailure ? uvc::log::Level::Error : uvc::log::Level::Warning,
            toString(AppState::Recovering),
            "Retrying profiles from the beginning",
            {{"retry_interval_ms", std::to_string(config_.daemon.retry_interval_ms)}});
        sleepWithStop(stop_requested_, config_.daemon.retry_interval_ms);
    }

    transitionTo(AppState::Stopping);
    logger_.log(uvc::log::Level::Info, toString(AppState::Stopping), "Clean SIGTERM/SIGINT shutdown");
    return 0;
}

}  // namespace uvc::app

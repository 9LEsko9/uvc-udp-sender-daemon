#include "gst/PipelineSupervisor.hpp"

#include "app/AppState.hpp"
#include "gst/GstDeleters.hpp"
#include "gst/PipelineValidator.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

namespace uvc::gst {
namespace {

std::int64_t steadyNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

#if UVC_SENDER_HAVE_GSTREAMER
struct VideoWatchState {
    std::atomic<std::int64_t> last_video_buffer_at_ms{0};
    std::atomic_bool saw_video_buffer{false};
};

GstPadProbeReturn videoBufferProbe(GstPad*, GstPadProbeInfo* info, gpointer userData) {
    auto* state = static_cast<VideoWatchState*>(userData);
    if (state != nullptr && (GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER) != 0U) {
        state->last_video_buffer_at_ms.store(steadyNowMs(), std::memory_order_relaxed);
        state->saw_video_buffer.store(true, std::memory_order_relaxed);
    }
    return GST_PAD_PROBE_OK;
}

void stopPipeline(GstElement* pipeline, int timeoutMs) {
    if (pipeline == nullptr) {
        return;
    }
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_element_get_state(pipeline, nullptr, nullptr, GST_MSECOND * timeoutMs);
}

void logGstError(const uvc::log::Logger& logger, GstMessage* message, uvc::log::Level level, const std::string& fallback) {
    GError* rawError = nullptr;
    char* rawDebug = nullptr;
    if (level == uvc::log::Level::Error) {
        gst_message_parse_error(message, &rawError, &rawDebug);
    } else {
        gst_message_parse_warning(message, &rawError, &rawDebug);
    }
    GErrorPtr error(rawError);
    GCharPtr debug(rawDebug);

    const std::string errorText = error != nullptr && error->message != nullptr ? error->message : fallback;
    const std::string debugText = debug != nullptr ? debug.get() : "";
    logger.log(level, uvc::app::toString(uvc::app::AppState::Running), errorText, {{"debug", debugText}});
}

bool videoStalled(const uvc::config::Config& config, const VideoWatchState& state) {
    if (!config.watchdog.enable_pipeline_stall_watch) {
        return false;
    }
    const auto elapsed = steadyNowMs() - state.last_video_buffer_at_ms.load(std::memory_order_relaxed);
    return elapsed > config.watchdog.video_stall_timeout_ms;
}

#endif

}  // namespace

std::string profileRunResultName(ProfileRunResult result) {
    switch (result) {
        case ProfileRunResult::StartupFailed:
            return "StartupFailed";
        case ProfileRunResult::RuntimeError:
            return "RuntimeError";
        case ProfileRunResult::EOS:
            return "EOS";
        case ProfileRunResult::VideoStall:
            return "VideoStall";
        case ProfileRunResult::StoppedBySignal:
            return "StoppedBySignal";
    }
    return "Unknown";
}

ProfileRunResult classifyGstError(bool sawVideoBuffer, int elapsedSincePlayingMs, int startupTimeoutMs) {
    if (!sawVideoBuffer || elapsedSincePlayingMs <= startupTimeoutMs) {
        return ProfileRunResult::StartupFailed;
    }
    return ProfileRunResult::RuntimeError;
}

PipelineSupervisor::PipelineSupervisor(
    const uvc::config::Config& config,
    std::atomic_bool& stopRequested,
    const uvc::log::Logger& logger,
    StartedCallback onStarted)
    : config_(config), stop_requested_(stopRequested), logger_(logger), on_started_(std::move(onStarted)) {}

ProfileRunResult PipelineSupervisor::runProfile(const PipelineProfile& profile, const std::string& pipelineDescription) {
#if !UVC_SENDER_HAVE_GSTREAMER
    (void)profile;
    (void)pipelineDescription;
    logger_.log(
        uvc::log::Level::Error,
        uvc::app::toString(uvc::app::AppState::StartingPipeline),
        "GStreamer support is unavailable in this build",
        {{"reason", "pkg-config gstreamer-1.0 not found"}});
    return ProfileRunResult::StartupFailed;
#else
    GError* rawError = nullptr;
    GstElementPtr pipeline(gst_parse_launch(pipelineDescription.c_str(), &rawError));
    GErrorPtr parseError(rawError);
    if (parseError != nullptr) {
        logger_.log(
            uvc::log::Level::Error,
            uvc::app::toString(uvc::app::AppState::BuildingPipeline),
            parseError->message != nullptr ? parseError->message : "failed to parse pipeline",
            {{"profile", profileName(profile.kind)}});
        if (pipeline != nullptr) {
            stopPipeline(pipeline.get(), config_.daemon.startup_timeout_ms);
        }
        return ProfileRunResult::StartupFailed;
    }
    if (pipeline == nullptr) {
        logger_.log(uvc::log::Level::Error, uvc::app::toString(uvc::app::AppState::BuildingPipeline), "gst_parse_launch returned null");
        return ProfileRunResult::StartupFailed;
    }

    const auto graphValidation = validatePipelineGraph(pipeline.get());
    if (!graphValidation.ok) {
        logger_.log(
            uvc::log::Level::Error,
            uvc::app::toString(uvc::app::AppState::BuildingPipeline),
            graphValidation.errors.empty() ? "pipeline graph validation failed" : graphValidation.errors.front(),
            {{"profile", profileName(profile.kind)}});
        stopPipeline(pipeline.get(), config_.daemon.startup_timeout_ms);
        return ProfileRunResult::StartupFailed;
    }
    if (!GST_IS_BIN(pipeline.get())) {
        logger_.log(uvc::log::Level::Error, uvc::app::toString(uvc::app::AppState::BuildingPipeline), "pipeline graph is not a GstBin");
        stopPipeline(pipeline.get(), config_.daemon.startup_timeout_ms);
        return ProfileRunResult::StartupFailed;
    }

    GstElementPtr parser(gst_bin_get_by_name(GST_BIN(pipeline.get()), "video_parser"));
    if (parser == nullptr) {
        logger_.log(uvc::log::Level::Error, uvc::app::toString(uvc::app::AppState::BuildingPipeline), "video_parser element not found");
        stopPipeline(pipeline.get(), config_.daemon.startup_timeout_ms);
        return ProfileRunResult::StartupFailed;
    }

    GstPadPtr parserSrcPad(gst_element_get_static_pad(parser.get(), "src"));
    if (parserSrcPad == nullptr) {
        logger_.log(uvc::log::Level::Error, uvc::app::toString(uvc::app::AppState::BuildingPipeline), "video_parser src pad not found");
        stopPipeline(pipeline.get(), config_.daemon.startup_timeout_ms);
        return ProfileRunResult::StartupFailed;
    }

    VideoWatchState watchState;
    watchState.last_video_buffer_at_ms.store(steadyNowMs(), std::memory_order_relaxed);
    const gulong probeId = gst_pad_add_probe(parserSrcPad.get(), GST_PAD_PROBE_TYPE_BUFFER, videoBufferProbe, &watchState, nullptr);

    GstBusPtr bus(gst_element_get_bus(pipeline.get()));
    if (bus == nullptr) {
        logger_.log(uvc::log::Level::Error, uvc::app::toString(uvc::app::AppState::BuildingPipeline), "pipeline bus not available");
        if (probeId != 0) {
            gst_pad_remove_probe(parserSrcPad.get(), probeId);
        }
        stopPipeline(pipeline.get(), config_.daemon.startup_timeout_ms);
        return ProfileRunResult::StartupFailed;
    }

    const auto setStateResult = gst_element_set_state(pipeline.get(), GST_STATE_PLAYING);
    if (setStateResult == GST_STATE_CHANGE_FAILURE) {
        logger_.log(uvc::log::Level::Error, uvc::app::toString(uvc::app::AppState::StartingPipeline), "failed to set pipeline PLAYING");
        if (probeId != 0) {
            gst_pad_remove_probe(parserSrcPad.get(), probeId);
        }
        stopPipeline(pipeline.get(), config_.daemon.startup_timeout_ms);
        return ProfileRunResult::StartupFailed;
    }

    if (setStateResult == GST_STATE_CHANGE_ASYNC) {
        const auto stateResult = gst_element_get_state(
            pipeline.get(),
            nullptr,
            nullptr,
            GST_MSECOND * config_.daemon.startup_timeout_ms);
        if (stateResult != GST_STATE_CHANGE_SUCCESS && stateResult != GST_STATE_CHANGE_NO_PREROLL) {
            logger_.log(uvc::log::Level::Error, uvc::app::toString(uvc::app::AppState::StartingPipeline), "pipeline startup timed out or failed");
            if (probeId != 0) {
                gst_pad_remove_probe(parserSrcPad.get(), probeId);
            }
            stopPipeline(pipeline.get(), config_.daemon.startup_timeout_ms);
            return ProfileRunResult::StartupFailed;
        }
    }

    if (on_started_) {
        on_started_();
    }

    const auto playingStartedAtMs = steadyNowMs();
    logger_.log(
        uvc::log::Level::Info,
        uvc::app::toString(uvc::app::AppState::Running),
        "Pipeline started",
        {{"profile", profileName(profile.kind)}});

    const auto cleanupAndReturn = [&](ProfileRunResult result) {
        if (probeId != 0) {
            gst_pad_remove_probe(parserSrcPad.get(), probeId);
        }
        stopPipeline(pipeline.get(), config_.daemon.startup_timeout_ms);
        return result;
    };

    while (true) {
        if (stop_requested_.load()) {
            logger_.log(uvc::log::Level::Info, uvc::app::toString(uvc::app::AppState::Stopping), "Stop requested");
            return cleanupAndReturn(ProfileRunResult::StoppedBySignal);
        }

        GstMessagePtr message(gst_bus_timed_pop_filtered(
            bus.get(),
            GST_MSECOND * config_.watchdog.bus_poll_timeout_ms,
            static_cast<GstMessageType>(
                GST_MESSAGE_ERROR |
                GST_MESSAGE_WARNING |
                GST_MESSAGE_EOS |
                GST_MESSAGE_STATE_CHANGED |
                GST_MESSAGE_STREAM_START |
                GST_MESSAGE_LATENCY)));

        if (message != nullptr) {
            switch (GST_MESSAGE_TYPE(message.get())) {
                case GST_MESSAGE_ERROR: {
                    logGstError(logger_, message.get(), uvc::log::Level::Error, "GStreamer error");
                    const auto elapsedSincePlayingMs = static_cast<int>(steadyNowMs() - playingStartedAtMs);
                    return cleanupAndReturn(classifyGstError(
                        watchState.saw_video_buffer.load(std::memory_order_relaxed),
                        elapsedSincePlayingMs,
                        config_.daemon.startup_timeout_ms));
                }
                case GST_MESSAGE_WARNING:
                    logGstError(logger_, message.get(), uvc::log::Level::Warning, "GStreamer warning");
                    break;
                case GST_MESSAGE_EOS:
                    logger_.log(uvc::log::Level::Error, uvc::app::toString(uvc::app::AppState::Running), "GStreamer EOS");
                    return cleanupAndReturn(ProfileRunResult::EOS);
                case GST_MESSAGE_LATENCY:
                    if (GST_IS_BIN(pipeline.get())) {
                        gst_bin_recalculate_latency(GST_BIN(pipeline.get()));
                    }
                    break;
                case GST_MESSAGE_STATE_CHANGED:
                case GST_MESSAGE_STREAM_START:
                default:
                    break;
            }
        }

        if (videoStalled(config_, watchState)) {
            logger_.log(
                uvc::log::Level::Error,
                uvc::app::toString(uvc::app::AppState::Running),
                "No video buffers within watchdog timeout",
                {{"reason", watchState.saw_video_buffer.load(std::memory_order_relaxed) ? "video_stall" : "first_video_buffer_timeout"}});
            return cleanupAndReturn(ProfileRunResult::VideoStall);
        }
    }
#endif
}

}  // namespace uvc::gst

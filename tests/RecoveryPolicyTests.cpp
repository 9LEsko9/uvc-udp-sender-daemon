#include "TestHarness.hpp"

#include "app/App.hpp"
#include "config/Config.hpp"
#include "gst/PipelineDescriptionBuilder.hpp"
#include "gst/PipelineProfile.hpp"
#include "gst/PipelineSupervisor.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace {

std::filesystem::path sourceRoot() {
#ifdef UVC_SENDER_SOURCE_DIR
    return std::filesystem::path(UVC_SENDER_SOURCE_DIR);
#else
    return std::filesystem::path("..");
#endif
}

std::string readText(const std::filesystem::path& path) {
    std::ifstream input(path);
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

std::filesystem::path audioResolverTestRoot() {
    auto root = std::filesystem::temp_directory_path() / "uvc-print-pipeline-audio-resolver";
    std::filesystem::remove_all(root);
    const auto videoTarget = root / "devices" / "platform" / "soc" / "usb1" / "1-1" / "1-1:1.0";
    const auto audioTarget = root / "devices" / "platform" / "soc" / "usb1" / "1-1" / "1-1:1.3";
    const auto videoClass = root / "class" / "video4linux" / "video0";
    const auto cardClass = root / "class" / "sound" / "card3";

    std::filesystem::create_directories(videoTarget);
    std::filesystem::create_directories(audioTarget);
    std::filesystem::create_directories(videoClass);
    std::filesystem::create_directories(cardClass);
    std::filesystem::create_directory_symlink(videoTarget, videoClass / "device");
    std::filesystem::create_directory_symlink(audioTarget, cardClass / "device");
    std::ofstream(cardClass / "id") << "Webcam\n";
    std::filesystem::create_directories(cardClass / "pcmC3D0c");
    return root;
}

}  // namespace

TEST_CASE(audio_profile_failure_falls_back_to_video_only_profile) {
    const auto remaining = uvc::app::remainingProfilesAfterStartupFailure(uvc::gst::PipelineProfileKind::MjpegAudio);

    test::require(!remaining.empty(), "remaining profiles should exist after mjpeg-audio failure");
    test::requireEqual(uvc::gst::profileName(remaining.front().kind), "mjpeg-video-only", "audio failure should first try video-only");
}

TEST_CASE(mjpeg_video_failure_falls_through_to_h264_audio) {
    const auto remaining = uvc::app::remainingProfilesAfterStartupFailure(uvc::gst::PipelineProfileKind::MjpegVideoOnly);

    test::require(!remaining.empty(), "remaining profiles should exist after mjpeg video-only failure");
    test::requireEqual(uvc::gst::profileName(remaining.front().kind), "h264-audio", "MJPEG failure should fall through to H264");
}

TEST_CASE(last_profile_failure_enters_recovery) {
    const auto remaining = uvc::app::remainingProfilesAfterStartupFailure(uvc::gst::PipelineProfileKind::H264VideoOnly);

    test::require(remaining.empty(), "last profile failure should leave no startup fallback profiles");
    test::require(uvc::app::shouldRecover(uvc::gst::ProfileRunResult::StartupFailed), "all startup failures should recover");
}

TEST_CASE(runtime_terminal_results_enter_recovery) {
    test::require(uvc::app::shouldRecover(uvc::gst::ProfileRunResult::RuntimeError), "runtime error should recover");
    test::require(uvc::app::shouldRecover(uvc::gst::ProfileRunResult::EOS), "EOS should recover");
    test::require(uvc::app::shouldRecover(uvc::gst::ProfileRunResult::VideoStall), "video stall should recover");
}

TEST_CASE(signal_terminal_result_stops_without_recovery) {
    test::require(uvc::app::shouldStop(uvc::gst::ProfileRunResult::StoppedBySignal), "signal should stop");
    test::require(!uvc::app::shouldRecover(uvc::gst::ProfileRunResult::StoppedBySignal), "signal should not recover");
}

TEST_CASE(retry_policy_is_infinite_for_mvp_defaults) {
    const auto config = uvc::config::Config::defaults();

    test::require(uvc::app::retryForever(config), "default recovery should retry forever");
    test::require(config.daemon.retry_interval_ms == 5000, "default recovery interval should be 5s");
}

TEST_CASE(supervisor_result_names_are_stable) {
    test::requireEqual(uvc::gst::profileRunResultName(uvc::gst::ProfileRunResult::StartupFailed), "StartupFailed", "result name");
    test::requireEqual(uvc::gst::profileRunResultName(uvc::gst::ProfileRunResult::RuntimeError), "RuntimeError", "result name");
    test::requireEqual(uvc::gst::profileRunResultName(uvc::gst::ProfileRunResult::EOS), "EOS", "result name");
    test::requireEqual(uvc::gst::profileRunResultName(uvc::gst::ProfileRunResult::VideoStall), "VideoStall", "result name");
    test::requireEqual(uvc::gst::profileRunResultName(uvc::gst::ProfileRunResult::StoppedBySignal), "StoppedBySignal", "result name");
}

TEST_CASE(supervisor_classifies_gstreamer_error_before_first_video_buffer_as_startup_failed) {
    test::require(
        uvc::gst::classifyGstError(false, 4000, 3000) == uvc::gst::ProfileRunResult::StartupFailed,
        "GStreamer error before first video buffer should allow audio-profile fallback");
    test::require(
        uvc::gst::classifyGstError(true, 100, 3000) == uvc::gst::ProfileRunResult::StartupFailed,
        "GStreamer error inside startup window should allow audio-profile fallback");
    test::require(
        uvc::gst::classifyGstError(true, 4000, 3000) == uvc::gst::ProfileRunResult::RuntimeError,
        "GStreamer error after first video buffer and startup window should remain a runtime failure");
}

TEST_CASE(supervisor_without_gstreamer_reports_startup_failed) {
#if !UVC_SENDER_HAVE_GSTREAMER
    auto config = uvc::config::Config::defaults();
    std::atomic_bool stopRequested{false};
    uvc::log::Logger logger;
    bool started = false;
    uvc::gst::PipelineSupervisor supervisor(config, stopRequested, logger, [&started] {
        started = true;
    });

    const auto result = supervisor.runProfile(uvc::gst::defaultProfileOrder().front(), "v4l2src ! jpegparse ! tcpserversink");

    test::require(result == uvc::gst::ProfileRunResult::StartupFailed, "no-GStreamer local build should fail startup");
    test::require(!started, "startup failure must not report the profile as started");
#else
    test::require(true, "GStreamer build uses runtime supervisor integration");
#endif
}

TEST_CASE(print_pipeline_path_renders_four_valid_profiles_without_runtime_creation) {
    const auto config = uvc::config::Config::defaults();

    const auto result = uvc::app::buildPrintablePipelineProfiles(config);

    test::require(result.ok, "print pipeline path should validate generated strings");
    test::requireContains(result.output, "profile=mjpeg-audio", "print output should contain mjpeg-audio");
    test::requireContains(result.output, "profile=mjpeg-video-only", "print output should contain mjpeg-video-only");
    test::requireContains(result.output, "profile=h264-audio", "print output should contain h264-audio");
    test::requireContains(result.output, "profile=h264-video-only", "print output should contain h264-video-only");
    test::requireContains(result.output, "matroskamux name=mux", "print output should contain mux");
    test::requireContains(result.output, "tcpserversink name=tcp_sink", "print output should contain TCP server sink");
    test::requireNotContains(result.output, "udpsink", "print output should not contain UDP sink");
    test::requireNotContains(result.output, "rndbuffersize", "print output should not contain UDP chunking in TCP server mode");
}

TEST_CASE(print_pipeline_path_honors_configured_codec_preference_order) {
    auto config = uvc::config::Config::defaults();
    config.video.preferred_codecs = {"h264", "mjpeg"};

    const auto result = uvc::app::buildPrintablePipelineProfiles(config);
    const auto h264Position = result.output.find("profile=h264-audio");
    const auto mjpegPosition = result.output.find("profile=mjpeg-audio");

    test::require(result.ok, "print pipeline path should validate preferred-codec generated strings");
    test::require(h264Position != std::string::npos, "print output should contain h264 audio profile");
    test::require(mjpegPosition != std::string::npos, "print output should contain mjpeg audio profile");
    test::require(h264Position < mjpegPosition, "configured h264 preference should be tried before mjpeg");
}

TEST_CASE(print_pipeline_path_resolves_auto_audio_device_before_rendering_profiles) {
    const auto config = uvc::config::Config::defaults();
    const auto result = uvc::app::buildPrintablePipelineProfiles(config, audioResolverTestRoot());

    test::require(result.ok, "print pipeline path should still validate generated strings");
    test::requireContains(result.output, "alsasrc name=audio_src device=hw:CARD=Webcam,DEV=0", "print output should contain paired audio device");
    test::requireNotContains(result.output, "alsasrc name=audio_src device=auto", "print output should not render unresolved auto device");
}

TEST_CASE(repo_default_config_matches_embedded_default) {
    const auto configPath = sourceRoot() / "config" / "uvc-udp-sender.ini";
    const auto fileText = readText(configPath);

    test::require(!fileText.empty(), "repo default config should exist");
    test::requireEqual(fileText, uvc::config::renderDefaultConfig(), "repo default config should match embedded default");
}

TEST_CASE(implementation_sources_do_not_use_direct_device_apis) {
    const std::vector<std::string> forbidden{
        "open(\"/dev/video",
        "ioctl",
        "mmap",
        "VIDIOC_",
        "snd_pcm_",
    };

    for (const auto& entry : std::filesystem::recursive_directory_iterator(sourceRoot() / "src")) {
        if (!entry.is_regular_file()) {
            continue;
        }
        const auto ext = entry.path().extension().string();
        if (ext != ".cpp" && ext != ".hpp") {
            continue;
        }
        const auto text = readText(entry.path());
        for (const auto& token : forbidden) {
            test::require(text.find(token) == std::string::npos, "forbidden direct API token in " + entry.path().string() + ": " + token);
        }
    }
}

TEST_CASE(generated_pipelines_do_not_contain_media_transform_elements) {
    const std::vector<std::string> forbidden{
        "decodebin",
        "jpegdec",
        "avdec_",
        "videoconvert",
        "videoscale",
        "videorate",
        "x264enc",
        "openh264enc",
        "jpegenc",
        "avenc_",
        "audioconvert",
        "audioresample",
        "voaacenc",
        "fdkaacenc",
        "opusenc",
        "lamemp3enc",
        "vorbisenc",
    };

    const auto config = uvc::config::Config::defaults();
    for (const auto& profile : uvc::gst::defaultProfileOrder()) {
        const auto pipeline = uvc::gst::buildPipelineDescription(config, profile);
        for (const auto& token : forbidden) {
            test::requireNotContains(pipeline, token, "generated pipeline should not contain transform element");
        }
    }
}

TEST_CASE(readme_and_systemd_include_required_runtime_instructions) {
    const auto readme = readText(sourceRoot() / "README.md");
    const auto service = readText(sourceRoot() / "systemd" / "uvc-udp-sender.service");

    test::requireContains(readme, "This daemon is a strict passthrough sender.", "README should state passthrough invariant");
    test::requireContains(readme, "ffplay", "README should include ffplay command");
    test::requireContains(readme, "tcp://<sender-ip>:5000", "README should document TCP client connection URL");
    test::requireContains(readme, "Failure matrix", "README should include failure matrix");
    test::requireContains(service, "ExecStart=/usr/local/bin/uvc-udp-sender --config /etc/uvc-udp-sender.ini", "systemd should use expected ExecStart");
    test::requireContains(service, "Restart=always", "systemd should restart daemon");
}

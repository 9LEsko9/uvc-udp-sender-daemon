#include "TestHarness.hpp"

#include "config/Config.hpp"

#include <fstream>
#include <string>

namespace {

bool hasErrorContaining(const uvc::config::ValidationResult& result, const std::string& text) {
    for (const auto& error : result.errors) {
        if (error.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

uvc::config::Config validConfig() {
    return uvc::config::Config::defaults();
}

}  // namespace

TEST_CASE(default_config_loads_expected_values) {
    const auto config = uvc::config::Config::defaults();

    test::require(config.daemon.retry_interval_ms == 5000, "retry interval should default to 5000");
    test::require(config.daemon.startup_timeout_ms == 3000, "startup timeout should default to 3000");
    test::require(config.media.strict_passthrough, "strict passthrough should default true");
    test::require(!config.media.allow_video_encode, "video encode should default false");
    test::require(config.video.device == "/dev/video0", "video device should default to /dev/video0");
    test::require(config.video.preferred_codecs.size() == 2, "preferred codecs should contain two entries");
    test::require(config.audio.enabled, "audio should default enabled");
    test::require(!config.audio.required, "audio should default optional");
    test::requireEqual(config.audio.device, "auto", "audio device should default to paired auto resolution");
    test::requireEqual(config.stream.mode, "tcp-server", "stream mode should default to tcp-server");
    test::requireEqual(config.stream.listen_host, "0.0.0.0", "listen host should default all interfaces");
    test::require(config.stream.port == 5000, "port should default 5000");
}

TEST_CASE(rendered_default_config_contains_all_sections) {
    const auto text = uvc::config::renderDefaultConfig();

    test::requireContains(text, "[daemon]", "default config should include daemon section");
    test::requireContains(text, "strict_passthrough=true", "default config should render strict passthrough");
    test::requireContains(text, "preferred_codecs=mjpeg,h264", "default config should render fixed codecs");
    test::requireContains(text, "device=/dev/video0", "default config should render video device");
    test::requireContains(text, "device=auto", "default config should render paired audio auto mode");
    test::requireContains(text, "mode=tcp-server", "default config should render TCP server mode");
    test::requireContains(text, "listen_host=0.0.0.0", "default config should render listen host");
    test::requireNotContains(text, "host=127.0.0.1", "default config should not render old receiver host");
    test::requireNotContains(text, "udp_chunk_min=", "default config should not render inactive UDP chunking");
    test::requireContains(text, "[watchdog]", "default config should include watchdog section");
    test::requireContains(text, "[logging]", "default config should include logging section");
}

TEST_CASE(missing_config_can_use_defaults) {
    const auto result = uvc::config::loadConfigFileOrDefault("/tmp/uvc-sender-missing-test.ini", true);

    test::require(result.ok, "missing config should be allowed when fallback is enabled");
    test::require(result.used_defaults, "missing config should report default fallback");
    test::require(result.config.stream.port == 5000, "fallback config should use default port");
}

TEST_CASE(invalid_port_is_rejected) {
    auto config = validConfig();
    config.stream.port = 70000;

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "invalid port should be rejected");
    test::require(hasErrorContaining(result, "port"), "port rejection should mention port");
}

TEST_CASE(non_tcp_server_stream_mode_is_rejected) {
    auto config = validConfig();
    config.stream.mode = "udp-push";

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "non TCP server stream mode should be rejected");
    test::require(hasErrorContaining(result, "stream.mode"), "mode rejection should mention stream.mode");
}

TEST_CASE(invalid_listen_host_is_rejected) {
    auto config = validConfig();
    config.stream.listen_host = "not-an-ip";

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "invalid listen host should be rejected");
    test::require(hasErrorContaining(result, "listen_host"), "listen host rejection should mention listen_host");
}

TEST_CASE(invalid_fps_is_rejected) {
    auto config = validConfig();
    config.video.fps = 0;

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "invalid fps should be rejected");
    test::require(hasErrorContaining(result, "fps"), "fps rejection should mention fps");
}

TEST_CASE(strict_passthrough_false_is_rejected) {
    auto config = validConfig();
    config.media.strict_passthrough = false;

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "strict passthrough false should be rejected");
    test::require(hasErrorContaining(result, "strict_passthrough"), "error should mention strict_passthrough");
}

TEST_CASE(allow_video_encode_true_is_rejected) {
    auto config = validConfig();
    config.media.allow_video_encode = true;

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "video encode allowance should be rejected");
    test::require(hasErrorContaining(result, "allow_video_encode"), "error should mention allow_video_encode");
}

TEST_CASE(allow_audio_resample_true_is_rejected) {
    auto config = validConfig();
    config.media.allow_audio_resample = true;

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "audio resample allowance should be rejected");
    test::require(hasErrorContaining(result, "allow_audio_resample"), "error should mention allow_audio_resample");
}

TEST_CASE(audio_required_false_is_accepted) {
    auto config = validConfig();
    config.audio.required = false;

    const auto result = uvc::config::validateConfig(config);

    test::require(result.ok, "optional audio should be accepted");
}

TEST_CASE(unsupported_codec_is_rejected) {
    auto config = validConfig();
    config.video.preferred_codecs = {"mjpeg", "vp9"};

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "unsupported codec should be rejected");
    test::require(hasErrorContaining(result, "preferred_codecs"), "error should mention preferred_codecs");
}

TEST_CASE(enabled_watchdog_requires_positive_timeouts) {
    auto config = validConfig();
    config.watchdog.enable_pipeline_stall_watch = true;
    config.watchdog.video_stall_timeout_ms = 0;

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "enabled watchdog should reject zero video timeout");
    test::require(hasErrorContaining(result, "video_stall_timeout_ms"), "error should mention video stall timeout");
}

TEST_CASE(audio_rate_must_be_positive) {
    auto config = validConfig();
    config.audio.rate = 0;

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "audio rate should be positive");
    test::require(hasErrorContaining(result, "audio.rate"), "error should mention audio rate");
}

TEST_CASE(audio_channels_are_limited_to_one_or_two) {
    auto config = validConfig();
    config.audio.channels = 6;

    const auto result = uvc::config::validateConfig(config);

    test::require(!result.ok, "audio channels should be limited for MVP");
    test::require(hasErrorContaining(result, "audio.channels"), "error should mention audio channels");
}

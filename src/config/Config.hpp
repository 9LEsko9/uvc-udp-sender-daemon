#pragma once

#include <string>
#include <vector>

namespace uvc::config {

struct ValidationResult {
    bool ok{true};
    std::vector<std::string> errors;
};

struct DaemonConfig {
    int retry_interval_ms{5000};
    int startup_timeout_ms{3000};
    bool restart_forever{true};
};

struct MediaConfig {
    bool strict_passthrough{true};
    bool allow_video_decode{false};
    bool allow_video_encode{false};
    bool allow_video_convert{false};
    bool allow_audio_encode{false};
    bool allow_audio_convert{false};
    bool allow_audio_resample{false};
};

struct VideoConfig {
    bool enabled{true};
    std::string device{"/dev/video0"};
    std::vector<std::string> preferred_codecs{"mjpeg", "h264"};
    int width{1920};
    int height{1080};
    int fps{30};
};

struct AudioConfig {
    bool enabled{true};
    std::string device{"default"};
    bool required{false};
    int rate{48000};
    int channels{2};
    bool retry_audio_after_recovery{true};
};

struct StreamConfig {
    std::string mux{"matroska"};
    std::string host{"127.0.0.1"};
    int port{5000};
    bool sync{false};
    bool async{false};
    bool use_rndbuffersize{true};
    int udp_chunk_min{1200};
    int udp_chunk_max{1400};
};

struct WatchdogConfig {
    bool enable_pipeline_stall_watch{true};
    int video_stall_timeout_ms{5000};
    int audio_stall_timeout_ms{10000};
    int bus_poll_timeout_ms{500};
};

struct LoggingConfig {
    std::string level{"info"};
    bool print_pipeline{true};
    bool print_caps{true};
    bool print_state_transitions{true};
};

struct Config {
    DaemonConfig daemon;
    MediaConfig media;
    VideoConfig video;
    AudioConfig audio;
    StreamConfig stream;
    WatchdogConfig watchdog;
    LoggingConfig logging;

    static Config defaults();
};

struct LoadResult {
    bool ok{true};
    bool used_defaults{false};
    Config config;
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
};

std::string renderDefaultConfig();
LoadResult loadConfigFileOrDefault(const std::string& path, bool allowMissing);
ValidationResult validateConfig(const Config& config);

}  // namespace uvc::config

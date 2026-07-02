#include "config/Config.hpp"

#include "config/IniParser.hpp"
#include "util/StringUtils.hpp"

#include <fstream>
#include <set>
#include <sstream>

namespace uvc::config {
namespace {

using Section = std::map<std::string, std::string>;

const Section* section(const IniDocument& document, const std::string& name) {
    const auto found = document.find(name);
    if (found == document.end()) {
        return nullptr;
    }
    return &found->second;
}

std::string getString(const Section* section, const std::string& key, const std::string& fallback) {
    if (section == nullptr) {
        return fallback;
    }
    const auto found = section->find(key);
    return found == section->end() ? fallback : found->second;
}

bool getBool(const Section* section, const std::string& key, bool fallback) {
    if (section == nullptr) {
        return fallback;
    }
    const auto found = section->find(key);
    if (found == section->end()) {
        return fallback;
    }
    return uvc::util::parseBool(found->second).value_or(fallback);
}

int getInt(const Section* section, const std::string& key, int fallback) {
    if (section == nullptr) {
        return fallback;
    }
    const auto found = section->find(key);
    if (found == section->end()) {
        return fallback;
    }
    return uvc::util::parseInt(found->second).value_or(fallback);
}

std::vector<std::string> getCodecList(const Section* section, const std::string& key, const std::vector<std::string>& fallback) {
    if (section == nullptr) {
        return fallback;
    }
    const auto found = section->find(key);
    if (found == section->end()) {
        return fallback;
    }
    std::vector<std::string> codecs;
    for (const auto& codec : uvc::util::splitCommaList(found->second)) {
        codecs.push_back(uvc::util::toLower(codec));
    }
    return codecs.empty() ? fallback : codecs;
}

void addError(ValidationResult& result, std::string error) {
    result.ok = false;
    result.errors.push_back(std::move(error));
}

bool isValidIpv4Address(std::string_view value) {
    const auto text = uvc::util::trim(value);
    if (text.empty()) {
        return false;
    }

    int octetCount = 0;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto dot = text.find('.', start);
        const auto end = dot == std::string::npos ? text.size() : dot;
        if (end == start) {
            return false;
        }

        const auto octetText = text.substr(start, end - start);
        for (const char ch : octetText) {
            if (ch < '0' || ch > '9') {
                return false;
            }
        }

        const auto octet = uvc::util::parseInt(octetText);
        if (!octet.has_value() || *octet < 0 || *octet > 255) {
            return false;
        }

        ++octetCount;
        if (dot == std::string::npos) {
            break;
        }
        start = dot + 1;
    }
    return octetCount == 4;
}

Config fromIni(const IniDocument& document) {
    Config config = Config::defaults();

    const auto* daemon = section(document, "daemon");
    config.daemon.retry_interval_ms = getInt(daemon, "retry_interval_ms", config.daemon.retry_interval_ms);
    config.daemon.startup_timeout_ms = getInt(daemon, "startup_timeout_ms", config.daemon.startup_timeout_ms);
    config.daemon.restart_forever = getBool(daemon, "restart_forever", config.daemon.restart_forever);

    const auto* media = section(document, "media");
    config.media.strict_passthrough = getBool(media, "strict_passthrough", config.media.strict_passthrough);
    config.media.allow_video_decode = getBool(media, "allow_video_decode", config.media.allow_video_decode);
    config.media.allow_video_encode = getBool(media, "allow_video_encode", config.media.allow_video_encode);
    config.media.allow_video_convert = getBool(media, "allow_video_convert", config.media.allow_video_convert);
    config.media.allow_audio_encode = getBool(media, "allow_audio_encode", config.media.allow_audio_encode);
    config.media.allow_audio_convert = getBool(media, "allow_audio_convert", config.media.allow_audio_convert);
    config.media.allow_audio_resample = getBool(media, "allow_audio_resample", config.media.allow_audio_resample);

    const auto* video = section(document, "video");
    config.video.enabled = getBool(video, "enabled", config.video.enabled);
    config.video.device = getString(video, "device", config.video.device);
    config.video.preferred_codecs = getCodecList(video, "preferred_codecs", config.video.preferred_codecs);
    config.video.width = getInt(video, "width", config.video.width);
    config.video.height = getInt(video, "height", config.video.height);
    config.video.fps = getInt(video, "fps", config.video.fps);

    const auto* audio = section(document, "audio");
    config.audio.enabled = getBool(audio, "enabled", config.audio.enabled);
    config.audio.device = getString(audio, "device", config.audio.device);
    config.audio.required = getBool(audio, "required", config.audio.required);
    config.audio.rate = getInt(audio, "rate", config.audio.rate);
    config.audio.channels = getInt(audio, "channels", config.audio.channels);
    config.audio.retry_audio_after_recovery = getBool(audio, "retry_audio_after_recovery", config.audio.retry_audio_after_recovery);

    const auto* stream = section(document, "stream");
    config.stream.mux = uvc::util::toLower(getString(stream, "mux", config.stream.mux));
    config.stream.mode = uvc::util::toLower(getString(stream, "mode", config.stream.mode));
    config.stream.listen_host = getString(stream, "listen_host", config.stream.listen_host);
    config.stream.port = getInt(stream, "port", config.stream.port);
    config.stream.sync = getBool(stream, "sync", config.stream.sync);
    config.stream.async = getBool(stream, "async", config.stream.async);

    const auto* watchdog = section(document, "watchdog");
    config.watchdog.enable_pipeline_stall_watch = getBool(watchdog, "enable_pipeline_stall_watch", config.watchdog.enable_pipeline_stall_watch);
    config.watchdog.video_stall_timeout_ms = getInt(watchdog, "video_stall_timeout_ms", config.watchdog.video_stall_timeout_ms);
    config.watchdog.audio_stall_timeout_ms = getInt(watchdog, "audio_stall_timeout_ms", config.watchdog.audio_stall_timeout_ms);
    config.watchdog.bus_poll_timeout_ms = getInt(watchdog, "bus_poll_timeout_ms", config.watchdog.bus_poll_timeout_ms);

    const auto* logging = section(document, "logging");
    config.logging.level = uvc::util::toLower(getString(logging, "level", config.logging.level));
    config.logging.print_pipeline = getBool(logging, "print_pipeline", config.logging.print_pipeline);
    config.logging.print_caps = getBool(logging, "print_caps", config.logging.print_caps);
    config.logging.print_state_transitions = getBool(logging, "print_state_transitions", config.logging.print_state_transitions);

    return config;
}

}  // namespace

Config Config::defaults() {
    return Config{};
}

std::string renderDefaultConfig() {
    const auto config = Config::defaults();
    std::ostringstream output;
    output << "[daemon]\n";
    output << "retry_interval_ms=" << config.daemon.retry_interval_ms << "\n";
    output << "startup_timeout_ms=" << config.daemon.startup_timeout_ms << "\n";
    output << "restart_forever=" << uvc::util::boolToString(config.daemon.restart_forever) << "\n\n";

    output << "[media]\n";
    output << "strict_passthrough=" << uvc::util::boolToString(config.media.strict_passthrough) << "\n";
    output << "allow_video_decode=" << uvc::util::boolToString(config.media.allow_video_decode) << "\n";
    output << "allow_video_encode=" << uvc::util::boolToString(config.media.allow_video_encode) << "\n";
    output << "allow_video_convert=" << uvc::util::boolToString(config.media.allow_video_convert) << "\n";
    output << "allow_audio_encode=" << uvc::util::boolToString(config.media.allow_audio_encode) << "\n";
    output << "allow_audio_convert=" << uvc::util::boolToString(config.media.allow_audio_convert) << "\n";
    output << "allow_audio_resample=" << uvc::util::boolToString(config.media.allow_audio_resample) << "\n\n";

    output << "[video]\n";
    output << "enabled=" << uvc::util::boolToString(config.video.enabled) << "\n";
    output << "device=" << config.video.device << "\n";
    output << "preferred_codecs=mjpeg,h264\n";
    output << "width=" << config.video.width << "\n";
    output << "height=" << config.video.height << "\n";
    output << "fps=" << config.video.fps << "\n\n";

    output << "[audio]\n";
    output << "enabled=" << uvc::util::boolToString(config.audio.enabled) << "\n";
    output << "device=" << config.audio.device << "\n";
    output << "required=" << uvc::util::boolToString(config.audio.required) << "\n";
    output << "rate=" << config.audio.rate << "\n";
    output << "channels=" << config.audio.channels << "\n";
    output << "retry_audio_after_recovery=" << uvc::util::boolToString(config.audio.retry_audio_after_recovery) << "\n\n";

    output << "[stream]\n";
    output << "mux=" << config.stream.mux << "\n";
    output << "mode=" << config.stream.mode << "\n";
    output << "listen_host=" << config.stream.listen_host << "\n";
    output << "port=" << config.stream.port << "\n";
    output << "sync=" << uvc::util::boolToString(config.stream.sync) << "\n";
    output << "async=" << uvc::util::boolToString(config.stream.async) << "\n\n";

    output << "[watchdog]\n";
    output << "enable_pipeline_stall_watch=" << uvc::util::boolToString(config.watchdog.enable_pipeline_stall_watch) << "\n";
    output << "video_stall_timeout_ms=" << config.watchdog.video_stall_timeout_ms << "\n";
    output << "audio_stall_timeout_ms=" << config.watchdog.audio_stall_timeout_ms << "\n";
    output << "bus_poll_timeout_ms=" << config.watchdog.bus_poll_timeout_ms << "\n\n";

    output << "[logging]\n";
    output << "level=" << config.logging.level << "\n";
    output << "print_pipeline=" << uvc::util::boolToString(config.logging.print_pipeline) << "\n";
    output << "print_caps=" << uvc::util::boolToString(config.logging.print_caps) << "\n";
    output << "print_state_transitions=" << uvc::util::boolToString(config.logging.print_state_transitions) << "\n";
    return output.str();
}

LoadResult loadConfigFileOrDefault(const std::string& path, bool allowMissing) {
    LoadResult result;
    result.config = Config::defaults();

    std::ifstream input(path);
    if (!input.good()) {
        if (allowMissing) {
            result.used_defaults = true;
            result.warnings.push_back("config file missing, using embedded defaults: " + path);
            return result;
        }
        result.ok = false;
        result.errors.push_back("config file not found: " + path);
        return result;
    }

    std::ostringstream buffer;
    buffer << input.rdbuf();
    result.config = fromIni(parseIni(buffer.str()));
    const auto validation = validateConfig(result.config);
    if (!validation.ok) {
        result.ok = false;
        result.errors = validation.errors;
    }
    return result;
}

ValidationResult validateConfig(const Config& config) {
    ValidationResult result;

    if (!config.media.strict_passthrough) {
        addError(result, "media.strict_passthrough=false is not supported");
    }
    if (config.media.allow_video_decode) {
        addError(result, "media.allow_video_decode=true is forbidden");
    }
    if (config.media.allow_video_encode) {
        addError(result, "media.allow_video_encode=true is forbidden");
    }
    if (config.media.allow_video_convert) {
        addError(result, "media.allow_video_convert=true is forbidden");
    }
    if (config.media.allow_audio_encode) {
        addError(result, "media.allow_audio_encode=true is forbidden");
    }
    if (config.media.allow_audio_convert) {
        addError(result, "media.allow_audio_convert=true is forbidden");
    }
    if (config.media.allow_audio_resample) {
        addError(result, "media.allow_audio_resample=true is forbidden");
    }
    if (config.stream.mux != "matroska") {
        addError(result, "stream.mux must be matroska");
    }
    if (config.stream.mode != "tcp-server") {
        addError(result, "stream.mode must be tcp-server for MVP");
    }
    if (!isValidIpv4Address(config.stream.listen_host)) {
        addError(result, "stream.listen_host must be a valid IPv4 listen address");
    }
    if (config.stream.port < 1 || config.stream.port > 65535) {
        addError(result, "stream.port must be in 1..65535");
    }
    if (config.daemon.retry_interval_ms <= 0) {
        addError(result, "daemon.retry_interval_ms must be positive");
    }
    if (config.daemon.startup_timeout_ms <= 0) {
        addError(result, "daemon.startup_timeout_ms must be positive");
    }
    if (config.video.width <= 0) {
        addError(result, "video.width must be positive");
    }
    if (config.video.height <= 0) {
        addError(result, "video.height must be positive");
    }
    if (config.video.fps <= 0) {
        addError(result, "video.fps must be positive");
    }

    const std::set<std::string> supportedCodecs{"mjpeg", "h264"};
    if (config.video.preferred_codecs.empty()) {
        addError(result, "video.preferred_codecs must contain mjpeg and/or h264");
    }
    for (const auto& codec : config.video.preferred_codecs) {
        if (supportedCodecs.count(uvc::util::toLower(codec)) == 0) {
            addError(result, "video.preferred_codecs contains unsupported codec: " + codec);
        }
    }

    if (config.watchdog.enable_pipeline_stall_watch) {
        if (config.watchdog.video_stall_timeout_ms <= 0) {
            addError(result, "watchdog.video_stall_timeout_ms must be positive");
        }
        if (config.watchdog.audio_stall_timeout_ms <= 0) {
            addError(result, "watchdog.audio_stall_timeout_ms must be positive");
        }
        if (config.watchdog.bus_poll_timeout_ms <= 0) {
            addError(result, "watchdog.bus_poll_timeout_ms must be positive");
        }
    }
    if (config.audio.rate <= 0) {
        addError(result, "audio.rate must be positive");
    }
    if (config.audio.channels != 1 && config.audio.channels != 2) {
        addError(result, "audio.channels must be 1 or 2 for MVP");
    }

    return result;
}

}  // namespace uvc::config

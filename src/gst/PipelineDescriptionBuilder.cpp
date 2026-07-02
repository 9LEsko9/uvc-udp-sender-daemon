#include "gst/PipelineDescriptionBuilder.hpp"

#include "util/StringUtils.hpp"

#include <sstream>
#include <set>

namespace uvc::gst {

std::vector<PipelineProfile> defaultProfileOrder() {
    return {
        {PipelineProfileKind::MjpegAudio, true},
        {PipelineProfileKind::MjpegVideoOnly, false},
        {PipelineProfileKind::H264Audio, true},
        {PipelineProfileKind::H264VideoOnly, false},
    };
}

std::string profileName(PipelineProfileKind kind) {
    switch (kind) {
        case PipelineProfileKind::MjpegAudio:
            return "mjpeg-audio";
        case PipelineProfileKind::MjpegVideoOnly:
            return "mjpeg-video-only";
        case PipelineProfileKind::H264Audio:
            return "h264-audio";
        case PipelineProfileKind::H264VideoOnly:
            return "h264-video-only";
    }
    return "unknown";
}

std::string videoCodecName(PipelineProfileKind kind) {
    switch (kind) {
        case PipelineProfileKind::MjpegAudio:
        case PipelineProfileKind::MjpegVideoOnly:
            return "mjpeg";
        case PipelineProfileKind::H264Audio:
        case PipelineProfileKind::H264VideoOnly:
            return "h264";
    }
    return "unknown";
}

std::vector<PipelineProfile> profilesForConfig(const uvc::config::Config& config) {
    std::vector<PipelineProfile> profiles;
    std::set<std::string> addedCodecs;

    for (const auto& configuredCodec : config.video.preferred_codecs) {
        const auto codec = uvc::util::toLower(configuredCodec);
        if (!addedCodecs.insert(codec).second) {
            continue;
        }
        if (codec == "mjpeg") {
            profiles.push_back({PipelineProfileKind::MjpegAudio, true});
            profiles.push_back({PipelineProfileKind::MjpegVideoOnly, false});
        } else if (codec == "h264") {
            profiles.push_back({PipelineProfileKind::H264Audio, true});
            profiles.push_back({PipelineProfileKind::H264VideoOnly, false});
        }
    }

    return profiles.empty() ? defaultProfileOrder() : profiles;
}

namespace {

bool isH264(PipelineProfileKind kind) {
    return kind == PipelineProfileKind::H264Audio || kind == PipelineProfileKind::H264VideoOnly;
}

void appendMuxAndSink(std::ostringstream& pipeline, const uvc::config::Config& config) {
    pipeline << "matroskamux name=mux streamable=true offset-to-zero=true min-cluster-duration=0 ! ";
    pipeline << "tcpserversink name=tcp_sink host=" << config.stream.listen_host << " port=" << config.stream.port
             << " sync=" << uvc::util::boolToString(config.stream.sync)
             << " async=" << uvc::util::boolToString(config.stream.async)
             << " buffers-max=90 buffers-soft-max=30 recover-policy=resync-latest\n";
}

void appendVideoBranch(std::ostringstream& pipeline, const uvc::config::Config& config, const PipelineProfile& profile) {
    pipeline << "v4l2src name=video_src device=" << config.video.device << " do-timestamp=true ! ";
    if (isH264(profile.kind)) {
        pipeline << "video/x-h264,width=" << config.video.width << ",height=" << config.video.height
                 << ",framerate=" << config.video.fps << "/1 ! ";
        pipeline << "h264parse name=video_parser config-interval=-1 ! ";
        pipeline << "video/x-h264,stream-format=avc,alignment=au ! ";
    } else {
        pipeline << "image/jpeg,width=" << config.video.width << ",height=" << config.video.height
                 << ",framerate=" << config.video.fps << "/1 ! ";
        pipeline << "jpegparse name=video_parser ! ";
    }
    pipeline << "queue leaky=downstream max-size-buffers=4 max-size-time=0 max-size-bytes=0 ! mux.\n";
}

void appendAudioBranch(std::ostringstream& pipeline, const uvc::config::Config& config) {
    pipeline << "alsasrc name=audio_src device=" << config.audio.device << " do-timestamp=true ! ";
    pipeline << "audio/x-raw,rate=" << config.audio.rate << ",channels=" << config.audio.channels << " ! ";
    pipeline << "queue leaky=downstream max-size-buffers=16 max-size-time=200000000 max-size-bytes=0 ! mux.\n";
}

}  // namespace

std::string buildPipelineDescription(const uvc::config::Config& config, const PipelineProfile& profile) {
    std::ostringstream pipeline;
    appendMuxAndSink(pipeline, config);
    appendVideoBranch(pipeline, config, profile);
    if (profile.include_audio) {
        appendAudioBranch(pipeline, config);
    }
    return pipeline.str();
}

}  // namespace uvc::gst

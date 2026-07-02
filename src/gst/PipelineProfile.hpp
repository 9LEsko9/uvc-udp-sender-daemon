#pragma once

#include <string>
#include <vector>

namespace uvc::gst {

enum class PipelineProfileKind {
    MjpegAudio,
    MjpegVideoOnly,
    H264Audio,
    H264VideoOnly,
};

struct PipelineProfile {
    PipelineProfileKind kind;
    bool include_audio;
};

std::vector<PipelineProfile> defaultProfileOrder();
std::string profileName(PipelineProfileKind kind);
std::string videoCodecName(PipelineProfileKind kind);

}  // namespace uvc::gst

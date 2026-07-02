#include "TestHarness.hpp"

#include "config/Config.hpp"
#include "gst/PipelineDescriptionBuilder.hpp"
#include "gst/PipelineProfile.hpp"
#include "gst/PipelineValidator.hpp"

#include <vector>

namespace {

uvc::config::Config defaultConfig() {
    auto config = uvc::config::Config::defaults();
    config.audio.device = "hw:CARD=Webcam,DEV=0";
    return config;
}

void requireNoForbiddenElements(const std::string& pipeline) {
    const auto validation = uvc::gst::validatePipelineString(pipeline);
    test::require(validation.ok, validation.errors.empty() ? "pipeline should validate" : validation.errors.front());
}

}  // namespace

TEST_CASE(default_profile_order_is_fixed_for_mvp) {
    const auto profiles = uvc::gst::defaultProfileOrder();

    test::require(profiles.size() == 4, "MVP should always expose four profiles");
    test::requireEqual(uvc::gst::profileName(profiles[0].kind), "mjpeg-audio", "profile 1 should be mjpeg-audio");
    test::requireEqual(uvc::gst::profileName(profiles[1].kind), "mjpeg-video-only", "profile 2 should be mjpeg-video-only");
    test::requireEqual(uvc::gst::profileName(profiles[2].kind), "h264-audio", "profile 3 should be h264-audio");
    test::requireEqual(uvc::gst::profileName(profiles[3].kind), "h264-video-only", "profile 4 should be h264-video-only");
}

TEST_CASE(mjpeg_audio_pipeline_contains_required_passthrough_elements) {
    const auto pipeline = uvc::gst::buildPipelineDescription(defaultConfig(), uvc::gst::defaultProfileOrder()[0]);

    test::requireContains(pipeline, "matroskamux name=mux streamable=true", "MJPEG audio should use named matroska mux");
    test::requireContains(pipeline, "tcpserversink name=tcp_sink host=0.0.0.0 port=5000", "MJPEG audio should use named TCP server sink");
    test::requireContains(pipeline, "buffers-max=90 buffers-soft-max=30", "TCP server sink should bound slow-client buffering");
    test::requireNotContains(pipeline, "recover-policy=", "TCP server sink should avoid target-unsupported recover-policy enum strings");
    test::requireNotContains(pipeline, "udpsink", "MJPEG audio should not use UDP push sink");
    test::requireNotContains(pipeline, "rndbuffersize", "MJPEG audio should not use UDP chunking in TCP server mode");
    test::requireContains(pipeline, "v4l2src name=video_src device=/dev/video0 do-timestamp=true", "MJPEG audio should use named video source");
    test::requireContains(pipeline, "image/jpeg,width=1920,height=1080,framerate=30/1", "MJPEG audio should request MJPEG caps");
    test::requireContains(pipeline, "jpegparse name=video_parser", "MJPEG audio should use named jpeg parser");
    test::requireContains(pipeline, "alsasrc name=audio_src device=hw:CARD=Webcam,DEV=0 do-timestamp=true", "MJPEG audio should use named audio source");
    test::requireContains(pipeline, "audio/x-raw,rate=32000,channels=2", "MJPEG audio should use raw audio caps");
    requireNoForbiddenElements(pipeline);
}

TEST_CASE(mjpeg_video_only_pipeline_excludes_audio_source) {
    const auto pipeline = uvc::gst::buildPipelineDescription(defaultConfig(), uvc::gst::defaultProfileOrder()[1]);

    test::requireContains(pipeline, "image/jpeg", "MJPEG video-only should request MJPEG");
    test::requireContains(pipeline, "jpegparse name=video_parser", "MJPEG video-only should use parser");
    test::requireContains(pipeline, "matroskamux name=mux", "MJPEG video-only should mux output");
    test::requireContains(pipeline, "tcpserversink name=tcp_sink", "MJPEG video-only should use TCP server sink");
    test::requireNotContains(pipeline, "udpsink", "MJPEG video-only should not use UDP sink");
    test::requireNotContains(pipeline, "rndbuffersize", "MJPEG video-only should not use UDP chunking");
    test::requireNotContains(pipeline, "alsasrc", "MJPEG video-only should not include audio source");
    requireNoForbiddenElements(pipeline);
}

TEST_CASE(h264_audio_pipeline_contains_avc_passthrough_caps) {
    const auto pipeline = uvc::gst::buildPipelineDescription(defaultConfig(), uvc::gst::defaultProfileOrder()[2]);

    test::requireContains(pipeline, "video/x-h264,width=1920,height=1080,framerate=30/1", "H264 audio should request H264 caps");
    test::requireContains(pipeline, "h264parse name=video_parser config-interval=-1", "H264 audio should use named h264 parser");
    test::requireContains(pipeline, "video/x-h264,stream-format=avc,alignment=au", "H264 audio should request AVC AU parser output");
    test::requireContains(pipeline, "audio/x-raw,rate=32000,channels=2", "H264 audio should include raw audio");
    requireNoForbiddenElements(pipeline);
}

TEST_CASE(h264_video_only_pipeline_excludes_audio_source) {
    const auto pipeline = uvc::gst::buildPipelineDescription(defaultConfig(), uvc::gst::defaultProfileOrder()[3]);

    test::requireContains(pipeline, "video/x-h264", "H264 video-only should request H264");
    test::requireContains(pipeline, "h264parse name=video_parser", "H264 video-only should use parser");
    test::requireNotContains(pipeline, "alsasrc", "H264 video-only should not include audio source");
    requireNoForbiddenElements(pipeline);
}

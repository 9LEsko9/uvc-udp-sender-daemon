#include "TestHarness.hpp"

#include "gst/PipelineValidator.hpp"

#include <string>
#include <vector>

TEST_CASE(validator_rejects_forbidden_elements) {
    const std::vector<std::string> forbidden{
        "decodebin",
        "jpegdec",
        "avdec_h264",
        "videoconvert",
        "videoscale",
        "x264enc",
        "jpegenc",
        "audioconvert",
        "audioresample",
        "voaacenc",
        "opusenc",
        "avenc_aac",
    };

    for (const auto& element : forbidden) {
        const auto result = uvc::gst::validatePipelineString("v4l2src ! " + element + " ! udpsink");
        test::require(!result.ok, "validator should reject " + element);
    }
}

TEST_CASE(validator_accepts_allowed_passthrough_elements) {
    const std::vector<std::string> allowed{
        "v4l2src",
        "alsasrc",
        "jpegparse",
        "h264parse",
        "queue",
        "matroskamux",
        "rndbuffersize",
        "udpsink",
    };

    for (const auto& element : allowed) {
        test::require(!uvc::gst::isForbiddenElementName(element), "factory should be allowed: " + element);
    }
}

TEST_CASE(validator_does_not_reject_forbidden_words_in_property_values) {
    const auto result = uvc::gst::validatePipelineString(
        "v4l2src name=video_src device=/tmp/decodebin-marker ! "
        "image/jpeg,width=1920,height=1080,framerate=30/1 ! "
        "jpegparse name=video_parser ! "
        "queue ! matroskamux name=mux ! udpsink name=udp_sink host=127.0.0.1 port=5000");

    test::require(result.ok, "validator should inspect element tokens rather than property substrings");
}

TEST_CASE(validator_rejects_obvious_forbidden_families) {
    const std::vector<std::string> forbidden{
        "avdec_mjpeg",
        "avenc_h264",
        "omxh264enc",
        "vaapih264enc",
        "audioresample",
    };

    for (const auto& element : forbidden) {
        test::require(uvc::gst::isForbiddenElementName(element), "family should be forbidden: " + element);
    }
}

TEST_CASE(validator_rejects_forbidden_element_at_new_top_level_chain) {
    const auto result = uvc::gst::validatePipelineString(
        "matroskamux name=mux ! udpsink name=udp_sink\n"
        "decodebin name=bad ! queue");

    test::require(!result.ok, "validator should reject forbidden elements at newline-separated chain starts");
}

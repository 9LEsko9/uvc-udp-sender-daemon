#include "gst/PipelineValidator.hpp"

#include "util/StringUtils.hpp"

#include <set>

namespace uvc::gst {
namespace {

bool startsWith(std::string_view value, std::string_view prefix) {
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

bool endsWith(std::string_view value, std::string_view suffix) {
    return value.size() >= suffix.size() && value.substr(value.size() - suffix.size()) == suffix;
}

void addError(ValidationResult& result, std::string error) {
    result.ok = false;
    result.errors.push_back(std::move(error));
}

std::string firstElementToken(std::string_view chunk) {
    auto text = uvc::util::trim(chunk);
    if (text.empty()) {
        return {};
    }
    if ((text.front() == '\'' && text.back() == '\'') || (text.front() == '"' && text.back() == '"')) {
        text = text.substr(1, text.size() - 2);
    }
    const auto space = text.find_first_of(" \t\r\n");
    auto token = space == std::string::npos ? text : text.substr(0, space);
    if (token.empty()) {
        return {};
    }
    if ((token.front() == '\'' && token.size() > 1) || (token.front() == '"' && token.size() > 1)) {
        token.erase(token.begin());
    }
    return uvc::util::toLower(token);
}

bool isCapsToken(std::string_view token) {
    return token.find('/') != std::string_view::npos || token.find(',') != std::string_view::npos;
}

bool isPadReference(std::string_view token) {
    return !token.empty() && token.back() == '.';
}

#if UVC_SENDER_HAVE_GSTREAMER
void validateElementFactory(GstElement* element, ValidationResult& result) {
    GstElementFactory* factory = gst_element_get_factory(element);
    if (factory == nullptr) {
        return;
    }
    const char* name = gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory));
    if (name != nullptr && isForbiddenElementName(name)) {
        addError(result, "forbidden GStreamer factory in graph: " + std::string(name));
    }
}
#endif

}  // namespace

bool isForbiddenElementName(std::string_view factoryName) {
    const auto name = uvc::util::toLower(factoryName);
    const std::set<std::string> exactForbidden{
        "decodebin",
        "decodebin3",
        "uridecodebin",
        "jpegdec",
        "videoconvert",
        "videoscale",
        "videorate",
        "x264enc",
        "openh264enc",
        "v4l2h264enc",
        "jpegenc",
        "audioconvert",
        "audioresample",
        "voaacenc",
        "fdkaacenc",
        "opusenc",
        "avenc_aac",
        "lamemp3enc",
        "vorbisenc",
    };

    if (exactForbidden.count(name) > 0) {
        return true;
    }
    if (startsWith(name, "avdec_") || startsWith(name, "avenc_")) {
        return true;
    }
    if (startsWith(name, "omx") || startsWith(name, "vaapi")) {
        return true;
    }
    if (endsWith(name, "enc") || endsWith(name, "dec")) {
        return true;
    }
    if (name.find("convert") != std::string::npos || name.find("resample") != std::string::npos) {
        return true;
    }
    return false;
}

ValidationResult validatePipelineString(const std::string& pipeline) {
    ValidationResult result;
    std::size_t start = 0;
    while (start <= pipeline.size()) {
        const auto separator = pipeline.find_first_of("!\n", start);
        const auto end = separator == std::string::npos ? pipeline.size() : separator;
        const auto token = firstElementToken(std::string_view(pipeline).substr(start, end - start));
        if (!token.empty() && !isCapsToken(token) && !isPadReference(token) && isForbiddenElementName(token)) {
            addError(result, "forbidden GStreamer element in pipeline string: " + token);
        }
        if (separator == std::string::npos) {
            break;
        }
        start = separator + 1;
    }
    return result;
}

ValidationResult validatePipelineGraph(GstElement* pipeline) {
    ValidationResult result;
#if UVC_SENDER_HAVE_GSTREAMER
    if (pipeline == nullptr) {
        addError(result, "pipeline graph is null");
        return result;
    }
    if (!GST_IS_BIN(pipeline)) {
        validateElementFactory(pipeline, result);
        return result;
    }

    GstIterator* iterator = gst_bin_iterate_recurse(GST_BIN(pipeline));
    GValue item = G_VALUE_INIT;
    bool done = false;
    while (!done) {
        switch (gst_iterator_next(iterator, &item)) {
            case GST_ITERATOR_OK: {
                auto* element = GST_ELEMENT(g_value_get_object(&item));
                validateElementFactory(element, result);
                g_value_reset(&item);
                break;
            }
            case GST_ITERATOR_RESYNC:
                gst_iterator_resync(iterator);
                break;
            case GST_ITERATOR_ERROR:
                addError(result, "failed to iterate GStreamer graph");
                done = true;
                break;
            case GST_ITERATOR_DONE:
                done = true;
                break;
        }
    }
    g_value_unset(&item);
    gst_iterator_free(iterator);
#else
    (void)pipeline;
#endif
    return result;
}

}  // namespace uvc::gst

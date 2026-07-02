#pragma once

#include <string>
#include <string_view>
#include <vector>

#if UVC_SENDER_HAVE_GSTREAMER
#include <gst/gst.h>
#else
struct _GstElement;
using GstElement = _GstElement;
#endif

namespace uvc::gst {

struct ValidationResult {
    bool ok{true};
    std::vector<std::string> errors;
};

bool isForbiddenElementName(std::string_view factoryName);
ValidationResult validatePipelineString(const std::string& pipeline);
ValidationResult validatePipelineGraph(GstElement* pipeline);

}  // namespace uvc::gst

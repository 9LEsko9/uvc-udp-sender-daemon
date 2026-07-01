#pragma once

#include "config/Config.hpp"
#include "gst/PipelineProfile.hpp"

#include <string>

namespace uvc::gst {

std::string buildPipelineDescription(const uvc::config::Config& config, const PipelineProfile& profile);

}  // namespace uvc::gst

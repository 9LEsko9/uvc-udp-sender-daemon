#pragma once

#include "config/Config.hpp"
#include "gst/PipelineProfile.hpp"

#include <string>
#include <vector>

namespace uvc::gst {

std::vector<PipelineProfile> profilesForConfig(const uvc::config::Config& config);
std::string buildPipelineDescription(const uvc::config::Config& config, const PipelineProfile& profile);

}  // namespace uvc::gst

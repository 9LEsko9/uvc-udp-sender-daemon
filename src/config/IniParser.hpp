#pragma once

#include <map>
#include <string>
#include <string_view>

namespace uvc::config {

using IniDocument = std::map<std::string, std::map<std::string, std::string>>;

IniDocument parseIni(std::string_view text);

}  // namespace uvc::config

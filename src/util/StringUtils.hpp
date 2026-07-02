#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace uvc::util {

std::string trim(std::string_view value);
std::string toLower(std::string_view value);
std::vector<std::string> splitCommaList(std::string_view value);
std::optional<bool> parseBool(std::string_view value);
std::optional<int> parseInt(std::string_view value);
std::string boolToString(bool value);

}  // namespace uvc::util

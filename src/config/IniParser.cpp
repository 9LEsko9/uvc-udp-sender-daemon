#include "config/IniParser.hpp"

#include "util/StringUtils.hpp"

#include <sstream>

namespace uvc::config {
namespace {

std::string stripComment(std::string_view line) {
    bool inQuote = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (ch == '"' || ch == '\'') {
            inQuote = !inQuote;
        }
        if (!inQuote && (ch == '#' || ch == ';')) {
            return uvc::util::trim(line.substr(0, i));
        }
    }
    return uvc::util::trim(line);
}

}  // namespace

IniDocument parseIni(std::string_view text) {
    IniDocument document;
    std::string currentSection;
    std::istringstream input(std::string{text});
    std::string rawLine;

    while (std::getline(input, rawLine)) {
        const auto line = stripComment(rawLine);
        if (line.empty()) {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            currentSection = uvc::util::toLower(uvc::util::trim(std::string_view(line).substr(1, line.size() - 2)));
            document[currentSection];
            continue;
        }
        const auto equals = line.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const auto key = uvc::util::toLower(uvc::util::trim(std::string_view(line).substr(0, equals)));
        const auto value = uvc::util::trim(std::string_view(line).substr(equals + 1));
        document[currentSection][key] = value;
    }

    return document;
}

}  // namespace uvc::config

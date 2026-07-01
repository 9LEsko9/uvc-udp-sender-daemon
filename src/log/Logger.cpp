#include "log/Logger.hpp"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace uvc::log {
namespace {

std::string formatValue(std::string_view value) {
    const bool needsQuotes = value.find_first_of(" \t\r\n\"") != std::string_view::npos;
    if (!needsQuotes) {
        return std::string(value);
    }
    std::string escaped;
    escaped.reserve(value.size() + 2);
    escaped.push_back('"');
    for (const char ch : value) {
        if (ch == '"' || ch == '\\') {
            escaped.push_back('\\');
        }
        escaped.push_back(ch);
    }
    escaped.push_back('"');
    return escaped;
}

}  // namespace

std::string levelName(Level level) {
    switch (level) {
        case Level::Info:
            return "INFO";
        case Level::Warning:
            return "WARNING";
        case Level::Error:
            return "ERROR";
    }
    return "INFO";
}

std::string utcTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const auto seconds = std::chrono::time_point_cast<std::chrono::seconds>(now);
    const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(now - seconds).count();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
    gmtime_r(&time, &utc);

    std::ostringstream output;
    output << std::put_time(&utc, "%Y-%m-%dT%H:%M:%S");
    output << '.' << std::setfill('0') << std::setw(3) << millis << 'Z';
    return output.str();
}

void Logger::log(Level level, std::string_view state, std::string_view message, const std::vector<Field>& fields) const {
    std::ostream& output = level == Level::Error ? std::cerr : std::cout;
    output << utcTimestamp() << ' ' << levelName(level) << " state=" << state;
    for (const auto& field : fields) {
        output << ' ' << field.key << '=' << formatValue(field.value);
    }
    output << " message=\"" << message << '"' << '\n';
}

}  // namespace uvc::log

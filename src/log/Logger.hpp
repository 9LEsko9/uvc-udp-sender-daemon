#pragma once

#include <iosfwd>
#include <string>
#include <string_view>
#include <vector>

namespace uvc::log {

enum class Level {
    Info,
    Warning,
    Error,
};

struct Field {
    std::string key;
    std::string value;
};

class Logger {
public:
    void log(Level level, std::string_view state, std::string_view message, const std::vector<Field>& fields = {}) const;
};

std::string levelName(Level level);
std::string utcTimestamp();

}  // namespace uvc::log

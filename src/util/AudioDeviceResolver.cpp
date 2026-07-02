#include "util/AudioDeviceResolver.hpp"

#include "util/StringUtils.hpp"

#include <algorithm>
#include <fstream>
#include <limits>
#include <optional>
#include <system_error>
#include <vector>

namespace uvc::util {
namespace {

bool startsWith(std::string_view value, std::string_view prefix) {
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

bool allDigits(std::string_view value) {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return ch >= '0' && ch <= '9';
    });
}

std::filesystem::path normalizedPath(const std::filesystem::path& path) {
    std::error_code ec;
    const auto canonical = std::filesystem::weakly_canonical(path, ec);
    return ec ? path.lexically_normal() : canonical;
}

std::string readTrimmedFile(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input.good()) {
        return {};
    }
    std::string value;
    std::getline(input, value);
    return trim(value);
}

std::string videoClassName(const std::string& videoDevice) {
    const auto name = std::filesystem::path(videoDevice).filename().string();
    if (!startsWith(name, "video")) {
        return {};
    }
    const auto suffix = std::string_view(name).substr(5);
    return allDigits(suffix) ? name : std::string{};
}

std::optional<int> cardNumberFromName(const std::string& name) {
    if (!startsWith(name, "card")) {
        return std::nullopt;
    }
    const auto suffix = std::string_view(name).substr(4);
    if (!allDigits(suffix)) {
        return std::nullopt;
    }
    return parseInt(suffix);
}

std::optional<int> capturePcmDeviceFromName(const std::string& name, int cardNumber) {
    const auto prefix = "pcmC" + std::to_string(cardNumber) + "D";
    if (!startsWith(name, prefix) || name.size() <= prefix.size() + 1 || name.back() != 'c') {
        return std::nullopt;
    }
    const auto deviceText = std::string_view(name).substr(prefix.size(), name.size() - prefix.size() - 1);
    if (!allDigits(deviceText)) {
        return std::nullopt;
    }
    return parseInt(deviceText);
}

std::optional<int> findLowestCapturePcmDevice(
    const std::filesystem::path& soundRoot,
    const std::filesystem::path& cardPath,
    int cardNumber) {
    int bestDevice = std::numeric_limits<int>::max();

    const auto scan = [&](const std::filesystem::path& root) {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(root, ec), end; it != end && !ec; it.increment(ec)) {
            const auto parsed = capturePcmDeviceFromName(it->path().filename().string(), cardNumber);
            if (parsed.has_value()) {
                bestDevice = std::min(bestDevice, *parsed);
            }
        }
    };

    scan(cardPath);
    scan(soundRoot);
    if (bestDevice == std::numeric_limits<int>::max()) {
        return std::nullopt;
    }
    return bestDevice;
}

std::filesystem::path commonAncestor(const std::filesystem::path& left, const std::filesystem::path& right) {
    std::vector<std::filesystem::path> leftParts;
    std::vector<std::filesystem::path> rightParts;
    for (const auto& part : left) {
        leftParts.push_back(part);
    }
    for (const auto& part : right) {
        rightParts.push_back(part);
    }

    std::filesystem::path common;
    const auto count = std::min(leftParts.size(), rightParts.size());
    for (std::size_t index = 0; index < count && leftParts[index] == rightParts[index]; ++index) {
        common /= leftParts[index];
    }
    return common;
}

int pathDepth(const std::filesystem::path& path) {
    int depth = 0;
    for (const auto& part : path) {
        (void)part;
        ++depth;
    }
    return depth;
}

bool isUsbDeviceComponent(std::string_view component) {
    const auto dash = component.find('-');
    if (dash == std::string_view::npos || dash == 0 || dash + 1 >= component.size()) {
        return false;
    }
    if (!allDigits(component.substr(0, dash))) {
        return false;
    }

    std::size_t start = dash + 1;
    while (start < component.size()) {
        auto end = component.find('.', start);
        if (end == std::string_view::npos) {
            end = component.size();
        }
        if (!allDigits(component.substr(start, end - start))) {
            return false;
        }
        start = end + 1;
    }
    return true;
}

bool containsUsbDeviceComponent(const std::filesystem::path& path) {
    for (const auto& part : path) {
        if (isUsbDeviceComponent(part.string())) {
            return true;
        }
    }
    return false;
}

std::string hwDeviceName(const std::string& cardId, int cardNumber, int pcmDevice) {
    const auto card = cardId.empty() ? std::to_string(cardNumber) : cardId;
    return "hw:CARD=" + card + ",DEV=" + std::to_string(pcmDevice);
}

}  // namespace

PairedAlsaCaptureDevice findPairedAlsaCaptureDevice(const std::string& videoDevice, const std::filesystem::path& sysRoot) {
    PairedAlsaCaptureDevice result;

    const auto videoName = videoClassName(videoDevice);
    if (videoName.empty()) {
        result.reason = "video.device is not a /dev/videoN-style path";
        return result;
    }

    const auto videoDeviceLink = sysRoot / "class" / "video4linux" / videoName / "device";
    std::error_code ec;
    if (!std::filesystem::exists(videoDeviceLink, ec)) {
        result.reason = "video sysfs device link not found";
        return result;
    }

    const auto videoPath = normalizedPath(videoDeviceLink);
    const auto soundRoot = sysRoot / "class" / "sound";
    if (!std::filesystem::exists(soundRoot, ec)) {
        result.reason = "sound sysfs class not found";
        return result;
    }

    int bestDepth = -1;
    for (std::filesystem::directory_iterator it(soundRoot, ec), end; it != end && !ec; it.increment(ec)) {
        const auto cardNumber = cardNumberFromName(it->path().filename().string());
        if (!cardNumber.has_value()) {
            continue;
        }

        const auto pcmDevice = findLowestCapturePcmDevice(soundRoot, it->path(), *cardNumber);
        if (!pcmDevice.has_value()) {
            continue;
        }

        const auto audioDeviceLink = it->path() / "device";
        if (!std::filesystem::exists(audioDeviceLink, ec)) {
            continue;
        }

        const auto audioPath = normalizedPath(audioDeviceLink);
        const auto common = commonAncestor(videoPath, audioPath);
        if (!containsUsbDeviceComponent(common)) {
            continue;
        }

        const int depth = pathDepth(common);
        if (depth <= bestDepth) {
            continue;
        }

        const auto cardId = readTrimmedFile(it->path() / "id");
        bestDepth = depth;
        result.found = true;
        result.card_id = cardId;
        result.card_number = *cardNumber;
        result.pcm_device = *pcmDevice;
        result.common_ancestor = common;
        result.device = hwDeviceName(cardId, *cardNumber, *pcmDevice);
        result.reason.clear();
    }

    if (!result.found) {
        result.reason = "paired USB ALSA capture device not found";
    }
    return result;
}

}  // namespace uvc::util

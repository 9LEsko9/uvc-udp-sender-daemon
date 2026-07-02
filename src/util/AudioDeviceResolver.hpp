#pragma once

#include <filesystem>
#include <string>

namespace uvc::util {

struct PairedAlsaCaptureDevice {
    bool found{false};
    std::string device;
    std::string card_id;
    int card_number{-1};
    int pcm_device{-1};
    std::filesystem::path common_ancestor;
    std::string reason;
};

PairedAlsaCaptureDevice findPairedAlsaCaptureDevice(
    const std::string& videoDevice,
    const std::filesystem::path& sysRoot = "/sys");

}  // namespace uvc::util

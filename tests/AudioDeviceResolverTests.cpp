#include "TestHarness.hpp"

#include "util/AudioDeviceResolver.hpp"

#include <filesystem>
#include <fstream>

namespace {

std::filesystem::path testRoot(const std::string& name) {
    auto root = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    return root;
}

void writeText(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path);
    output << text;
}

void addVideoDevice(const std::filesystem::path& root) {
    const auto videoTarget = root / "devices" / "platform" / "soc" / "usb1" / "1-1" / "1-1:1.0";
    std::filesystem::create_directories(videoTarget);
    std::filesystem::create_directories(root / "class" / "video4linux" / "video0");
    std::filesystem::create_directory_symlink(videoTarget, root / "class" / "video4linux" / "video0" / "device");
}

void addSoundCard(
    const std::filesystem::path& root,
    int cardNumber,
    const std::string& cardId,
    const std::filesystem::path& deviceTarget,
    int pcmDevice) {
    const auto cardPath = root / "class" / "sound" / ("card" + std::to_string(cardNumber));
    std::filesystem::create_directories(deviceTarget);
    std::filesystem::create_directories(cardPath);
    std::filesystem::create_directory_symlink(deviceTarget, cardPath / "device");
    writeText(cardPath / "id", cardId + "\n");
    std::filesystem::create_directories(cardPath / ("pcmC" + std::to_string(cardNumber) + "D" + std::to_string(pcmDevice) + "c"));
}

}  // namespace

TEST_CASE(audio_resolver_finds_usb_audio_card_paired_with_configured_video_device) {
    const auto root = testRoot("uvc-audio-resolver-paired");
    addVideoDevice(root);
    addSoundCard(root, 2, "ahubhdmi", root / "devices" / "platform" / "ahub", 0);
    addSoundCard(root, 3, "Webcam", root / "devices" / "platform" / "soc" / "usb1" / "1-1" / "1-1:1.3", 0);

    const auto result = uvc::util::findPairedAlsaCaptureDevice("/dev/video0", root);

    test::require(result.found, "paired USB audio device should be found");
    test::requireEqual(result.device, "hw:CARD=Webcam,DEV=0", "paired device should use strict ALSA hw device");
}

TEST_CASE(audio_resolver_does_not_select_unrelated_platform_capture_device) {
    const auto root = testRoot("uvc-audio-resolver-unrelated");
    addVideoDevice(root);
    addSoundCard(root, 2, "ahubhdmi", root / "devices" / "platform" / "ahub", 0);

    const auto result = uvc::util::findPairedAlsaCaptureDevice("/dev/video0", root);

    test::require(!result.found, "unrelated platform audio should not be selected as paired webcam audio");
}

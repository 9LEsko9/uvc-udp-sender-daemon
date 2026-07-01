#include "app/App.hpp"
#include "config/Config.hpp"
#include "util/SignalHandler.hpp"

#include <atomic>
#include <iostream>
#include <string>

namespace {

enum class CliMode {
    Run,
    PrintDefaultConfig,
    ValidateConfig,
    PrintPipeline,
};

struct CliOptions {
    CliMode mode{CliMode::Run};
    std::string config_path{"/etc/uvc-udp-sender.ini"};
};

void printUsage() {
    std::cerr << "Usage:\n";
    std::cerr << "  uvc-udp-sender --config /etc/uvc-udp-sender.ini\n";
    std::cerr << "  uvc-udp-sender --print-default-config\n";
    std::cerr << "  uvc-udp-sender --validate-config /etc/uvc-udp-sender.ini\n";
    std::cerr << "  uvc-udp-sender --print-pipeline /etc/uvc-udp-sender.ini\n";
}

bool parseArgs(int argc, char** argv, CliOptions& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--print-default-config") {
            options.mode = CliMode::PrintDefaultConfig;
        } else if (arg == "--config") {
            if (i + 1 >= argc) {
                return false;
            }
            options.mode = CliMode::Run;
            options.config_path = argv[++i];
        } else if (arg == "--validate-config") {
            if (i + 1 >= argc) {
                return false;
            }
            options.mode = CliMode::ValidateConfig;
            options.config_path = argv[++i];
        } else if (arg == "--print-pipeline") {
            if (i + 1 >= argc) {
                return false;
            }
            options.mode = CliMode::PrintPipeline;
            options.config_path = argv[++i];
        } else {
            return false;
        }
    }
    return true;
}

void printErrors(const std::vector<std::string>& errors) {
    for (const auto& error : errors) {
        std::cerr << error << '\n';
    }
}

}  // namespace

int main(int argc, char** argv) {
    CliOptions options;
    if (!parseArgs(argc, argv, options)) {
        printUsage();
        return 2;
    }

    if (options.mode == CliMode::PrintDefaultConfig) {
        std::cout << uvc::config::renderDefaultConfig();
        return 0;
    }

    const bool allowMissingConfig = options.mode == CliMode::Run;
    auto loadResult = uvc::config::loadConfigFileOrDefault(options.config_path, allowMissingConfig);
    if (!loadResult.ok) {
        printErrors(loadResult.errors);
        return 1;
    }

    const auto validation = uvc::config::validateConfig(loadResult.config);
    if (!validation.ok) {
        printErrors(validation.errors);
        return 1;
    }

    if (options.mode == CliMode::ValidateConfig) {
        return 0;
    }

    if (options.mode == CliMode::PrintPipeline) {
        const auto result = uvc::app::buildPrintablePipelineProfiles(loadResult.config);
        if (!result.ok) {
            printErrors(result.errors);
            return 1;
        }
        std::cout << result.output;
        return 0;
    }

    std::atomic_bool stopRequested{false};
    uvc::util::installSignalHandlers(stopRequested);
    uvc::app::App app(loadResult.config, stopRequested);
    return app.run();
}

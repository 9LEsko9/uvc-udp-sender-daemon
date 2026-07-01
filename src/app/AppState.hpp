#pragma once

#include <string>

namespace uvc::app {

enum class AppState {
    NotInitialized,
    Initializing,
    DiscoveringDevices,
    BuildingPipeline,
    StartingPipeline,
    Running,
    Recovering,
    Stopping,
    FatalError
};

inline std::string toString(AppState state) {
    switch (state) {
        case AppState::NotInitialized:
            return "NotInitialized";
        case AppState::Initializing:
            return "Initializing";
        case AppState::DiscoveringDevices:
            return "DiscoveringDevices";
        case AppState::BuildingPipeline:
            return "BuildingPipeline";
        case AppState::StartingPipeline:
            return "StartingPipeline";
        case AppState::Running:
            return "Running";
        case AppState::Recovering:
            return "Recovering";
        case AppState::Stopping:
            return "Stopping";
        case AppState::FatalError:
            return "FatalError";
    }
    return "Unknown";
}

}  // namespace uvc::app

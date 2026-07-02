#include "TestHarness.hpp"

#include "app/App.hpp"
#include "app/AppState.hpp"

TEST_CASE(app_state_names_match_required_enum) {
    test::requireEqual(uvc::app::toString(uvc::app::AppState::NotInitialized), "NotInitialized", "state name");
    test::requireEqual(uvc::app::toString(uvc::app::AppState::Initializing), "Initializing", "state name");
    test::requireEqual(uvc::app::toString(uvc::app::AppState::DiscoveringDevices), "DiscoveringDevices", "state name");
    test::requireEqual(uvc::app::toString(uvc::app::AppState::BuildingPipeline), "BuildingPipeline", "state name");
    test::requireEqual(uvc::app::toString(uvc::app::AppState::StartingPipeline), "StartingPipeline", "state name");
    test::requireEqual(uvc::app::toString(uvc::app::AppState::Running), "Running", "state name");
    test::requireEqual(uvc::app::toString(uvc::app::AppState::Recovering), "Recovering", "state name");
    test::requireEqual(uvc::app::toString(uvc::app::AppState::Stopping), "Stopping", "state name");
    test::requireEqual(uvc::app::toString(uvc::app::AppState::FatalError), "FatalError", "state name");
}

TEST_CASE(state_machine_allows_required_startup_path) {
    test::require(uvc::app::isValidTransition(uvc::app::AppState::NotInitialized, uvc::app::AppState::Initializing), "NotInitialized -> Initializing");
    test::require(uvc::app::isValidTransition(uvc::app::AppState::Initializing, uvc::app::AppState::DiscoveringDevices), "Initializing -> DiscoveringDevices");
    test::require(uvc::app::isValidTransition(uvc::app::AppState::DiscoveringDevices, uvc::app::AppState::BuildingPipeline), "DiscoveringDevices -> BuildingPipeline");
    test::require(uvc::app::isValidTransition(uvc::app::AppState::BuildingPipeline, uvc::app::AppState::StartingPipeline), "BuildingPipeline -> StartingPipeline");
    test::require(uvc::app::isValidTransition(uvc::app::AppState::StartingPipeline, uvc::app::AppState::Running), "StartingPipeline -> Running");
}

TEST_CASE(state_machine_allows_recovery_and_stop_paths) {
    test::require(uvc::app::isValidTransition(uvc::app::AppState::Running, uvc::app::AppState::Recovering), "Running -> Recovering");
    test::require(uvc::app::isValidTransition(uvc::app::AppState::Recovering, uvc::app::AppState::DiscoveringDevices), "Recovering -> DiscoveringDevices");
    test::require(uvc::app::isValidTransition(uvc::app::AppState::Running, uvc::app::AppState::Stopping), "Running -> Stopping");
    test::require(uvc::app::isValidTransition(uvc::app::AppState::Initializing, uvc::app::AppState::FatalError), "Initializing -> FatalError");
}

TEST_CASE(state_machine_allows_startup_failure_profile_fallback) {
    test::require(
        uvc::app::isValidTransition(uvc::app::AppState::StartingPipeline, uvc::app::AppState::BuildingPipeline),
        "Startup failure should allow immediate next profile build without claiming Running");
}

TEST_CASE(state_machine_rejects_invalid_shortcuts) {
    test::require(!uvc::app::isValidTransition(uvc::app::AppState::NotInitialized, uvc::app::AppState::Running), "cannot jump directly to Running");
    test::require(!uvc::app::isValidTransition(uvc::app::AppState::Running, uvc::app::AppState::BuildingPipeline), "Running should recover before rebuilding");
}

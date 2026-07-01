# uvc-udp-sender-daemon Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the C++20 `uvc-udp-sender` daemon MVP that sends one strict passthrough Matroska-over-UDP stream and recovers forever from device/runtime failures.

**Architecture:** `main.cpp` stays thin and delegates to isolated modules. `config/` owns INI/defaults/validation; `app/` owns state, profile order, fallback, and recovery; `gst/` owns fixed profile rendering, no-transcoding validation, and one-profile GStreamer lifecycle; `log/` and `util/` own logging and signal helpers.

**Tech Stack:** C++20, CMake, CTest, pkg-config, GStreamer 1.0 C API, systemd unit, no external C++ test framework.

## Global Constraints

- Keep the mandatory source layout from `docs/superpowers/specs/2026-07-02-uvc-udp-sender-daemon-design.md`.
- Do not add decoders, encoders, converters, resamplers, `decodebin`, or auto-plugging elements.
- Do not use direct V4L2/ALSA APIs: no `open("/dev/video...")`, `ioctl`, `mmap`, `VIDIOC_*`, or `snd_pcm_*`.
- Do not use manual UDP sockets or manual frame reading.
- `PipelineSupervisor` owns one selected profile lifecycle and returns only `StartupFailed`, `RuntimeError`, `EOS`, `VideoStall`, or `StoppedBySignal`.
- `App` owns fallback order and recovery policy.
- Graph-level validation runs after `gst_parse_launch` and before pad-probe installation or `GST_STATE_PLAYING`.
- `DiscoveringDevices` is logical only; device availability is inferred through strict GStreamer profile startup/negotiation.
- CTest must run without a real camera.

---

## File Map

- Create `CMakeLists.txt`: project, GStreamer pkg-config, library, daemon executable, CTest executable.
- Create `src/config/Config.hpp/.cpp`: typed config structs, defaults, rendering, load, validation.
- Create `src/config/IniParser.hpp/.cpp`: section/key parser with comments and whitespace.
- Create `src/log/Logger.hpp/.cpp`: structured UTC stdout/stderr logging.
- Create `src/util/StringUtils.hpp/.cpp`: trim, split, lowercase, boolean/numeric helpers.
- Create `src/util/SignalHandler.hpp/.cpp`: SIGTERM/SIGINT atomic stop flag.
- Create `src/gst/PipelineProfile.hpp`: fixed four-profile model and names.
- Create `src/gst/PipelineDescriptionBuilder.hpp/.cpp`: strict profile string generation.
- Create `src/gst/PipelineValidator.hpp/.cpp`: string and graph forbidden-element validation.
- Create `src/gst/GstDeleters.hpp`: RAII deleters for GStreamer pointers.
- Create `src/gst/PipelineSupervisor.hpp/.cpp`: create, validate, start, bus loop, stall detection, cleanup.
- Create `src/app/AppState.hpp`: exact `AppState` enum plus string conversion.
- Create `src/app/App.hpp/.cpp`: state transitions, profile fallback, recovery loop.
- Create `src/main.cpp`: CLI parsing, signal setup, handoff.
- Create `tests/test_main.cpp`: tiny test harness.
- Create `tests/ConfigTests.cpp`, `tests/PipelineDescriptionBuilderTests.cpp`, `tests/PipelineValidatorTests.cpp`, `tests/StateMachineTests.cpp`, `tests/RecoveryPolicyTests.cpp`.
- Create `config/uvc-udp-sender.ini`, `systemd/uvc-udp-sender.service`, `README.md`.

---

### Task 1: CMake Skeleton And Test Harness

**Files:**
- Create: `CMakeLists.txt`
- Create: `tests/test_main.cpp`

**Interfaces:**
- Produces: `uvc_sender_core` static library target, `uvc-udp-sender` executable target, `uvc_sender_tests` CTest target.
- Produces: test harness functions `void registerTest(const std::string&, std::function<void()>);`, `void require(bool, const std::string&);`, and macro `TEST_CASE(name)`.

- [ ] **Step 1: Write failing harness build test**

Create `tests/test_main.cpp` with one self-test:

```cpp
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace test {
using TestFn = std::function<void()>;
struct Case { std::string name; TestFn fn; };
std::vector<Case>& registry();
void registerTest(const std::string& name, TestFn fn);
void require(bool condition, const std::string& message);
}

#define TEST_CASE(name) \
    static void name(); \
    namespace { const bool name##_registered = [] { test::registerTest(#name, name); return true; }(); } \
    static void name()

TEST_CASE(harness_runs_registered_tests) {
    test::require(true, "harness should execute registered tests");
}

std::vector<test::Case>& test::registry() {
    static std::vector<Case> cases;
    return cases;
}

void test::registerTest(const std::string& name, TestFn fn) {
    registry().push_back(Case{name, std::move(fn)});
}

void test::require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

int main() {
    int failures = 0;
    for (const auto& testCase : test::registry()) {
        try {
            testCase.fn();
            std::cout << "[PASS] " << testCase.name << '\n';
        } catch (const std::exception& ex) {
            ++failures;
            std::cerr << "[FAIL] " << testCase.name << ": " << ex.what() << '\n';
        }
    }
    return failures == 0 ? 0 : 1;
}
```

- [ ] **Step 2: Verify RED**

Run: `cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure`

Expected: FAIL because `CMakeLists.txt` does not exist yet.

- [ ] **Step 3: Add minimal CMake**

Create `CMakeLists.txt` with C++20, pkg-config GStreamer discovery, source variables, core library, daemon target, test target, and CTest registration.

- [ ] **Step 4: Verify GREEN**

Run: `cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure`

Expected: PASS with one harness test if GStreamer development packages are present. If GStreamer is absent on the local machine, record the configure failure and continue implementation against the Linux target requirement.

---

### Task 2: Config Structs, Defaults, INI Parser, And Validation

**Files:**
- Create: `src/util/StringUtils.hpp`
- Create: `src/util/StringUtils.cpp`
- Create: `src/config/IniParser.hpp`
- Create: `src/config/IniParser.cpp`
- Create: `src/config/Config.hpp`
- Create: `src/config/Config.cpp`
- Create: `tests/ConfigTests.cpp`

**Interfaces:**
- Produces: `uvc::config::Config Config::defaults();`
- Produces: `std::string renderDefaultConfig();`
- Produces: `LoadResult loadConfigFileOrDefault(const std::string& path, bool allowMissing);`
- Produces: `ValidationResult validateConfig(const Config& config);`
- Produces: `std::map<std::string, std::map<std::string, std::string>> parseIni(std::string_view text);`

- [ ] **Step 1: Write failing config tests**

Create tests for default values, default rendering, missing config fallback, invalid port, invalid fps, `strict_passthrough=false`, `allow_video_encode=true`, `allow_audio_resample=true`, `audio.required=false`, invalid codec, invalid chunk bounds, invalid watchdog timeouts, invalid audio rate, and invalid audio channels.

- [ ] **Step 2: Verify RED**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: FAIL because config headers/functions do not exist.

- [ ] **Step 3: Implement string helpers and INI parser**

Implement ASCII trim, lowercase, comma splitting, bool parsing, integer parsing, section parsing, comment stripping for `#` and `;`, and `key=value` parsing.

- [ ] **Step 4: Implement config defaults/render/load/validate**

Implement typed structs for `[daemon]`, `[media]`, `[video]`, `[audio]`, `[stream]`, `[watchdog]`, and `[logging]`; render the exact default INI; load user values over defaults; return validation errors without throwing for expected invalid config.

- [ ] **Step 5: Verify GREEN**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: PASS for harness and config tests.

---

### Task 3: Logger, Pipeline Profiles, Builder, And String Validator

**Files:**
- Create: `src/log/Logger.hpp`
- Create: `src/log/Logger.cpp`
- Create: `src/gst/PipelineProfile.hpp`
- Create: `src/gst/PipelineDescriptionBuilder.hpp`
- Create: `src/gst/PipelineDescriptionBuilder.cpp`
- Create: `src/gst/PipelineValidator.hpp`
- Create: `src/gst/PipelineValidator.cpp`
- Create: `tests/PipelineDescriptionBuilderTests.cpp`
- Create: `tests/PipelineValidatorTests.cpp`

**Interfaces:**
- Produces: `std::vector<PipelineProfile> defaultProfileOrder();`
- Produces: `std::string profileName(PipelineProfileKind kind);`
- Produces: `std::string buildPipelineDescription(const Config&, const PipelineProfile&);`
- Produces: `ValidationResult validatePipelineString(const std::string& pipeline);`
- Produces: `bool isForbiddenElementName(std::string_view factoryName);`

- [ ] **Step 1: Write failing builder and validator tests**

Test all four generated profiles for required caps/elements/names, exact order, UDP host/port, raw audio only, absence of forbidden elements, and validation acceptance. Test validator rejection for `decodebin`, `jpegdec`, `avdec_h264`, `videoconvert`, `videoscale`, `x264enc`, `jpegenc`, `audioconvert`, `audioresample`, `voaacenc`, `opusenc`, `avenc_aac`, and safe acceptance for `v4l2src`, `alsasrc`, `jpegparse`, `h264parse`, `queue`, `matroskamux`, `rndbuffersize`, and `udpsink`.

- [ ] **Step 2: Verify RED**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: FAIL because builder/profile/validator APIs do not exist.

- [ ] **Step 3: Implement logger and profiles**

Implement UTC timestamp formatting, stdout/stderr level routing, `AppState` string input as text, profile structs, fixed profile names, and fixed order.

- [ ] **Step 4: Implement strict pipeline builder**

Render named elements: `video_src`, `video_parser`, `audio_src`, `mux`, `udp_sink`. Render only the allowed profile strings and typed config values.

- [ ] **Step 5: Implement token-aware string validator**

Tokenize pipeline element chunks around `!`, take the first element token before properties, remove optional quotes around caps chunks, ignore caps-only chunks, match exact forbidden names and forbidden families while preserving allowed parser/source names.

- [ ] **Step 6: Verify GREEN**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: PASS for harness, config, builder, and validator tests.

---

### Task 4: Signal Handling, AppState, And Recovery Policy

**Files:**
- Create: `src/util/SignalHandler.hpp`
- Create: `src/util/SignalHandler.cpp`
- Create: `src/app/AppState.hpp`
- Create: `src/app/App.hpp`
- Create: `src/app/App.cpp`
- Create: `tests/StateMachineTests.cpp`
- Create: `tests/RecoveryPolicyTests.cpp`

**Interfaces:**
- Produces: exact `enum class AppState`.
- Produces: `std::string toString(AppState state);`
- Produces: `std::vector<AppState> validTransitionPathForStartup();`
- Produces: `std::vector<PipelineProfile> nextProfilesAfterFailure(ProfileRunResult result);`
- Produces: `bool shouldRecover(ProfileRunResult result);`
- Produces: `bool shouldStop(ProfileRunResult result);`
- Produces: `void installSignalHandlers(std::atomic_bool& stopRequested);`

- [ ] **Step 1: Write failing state/recovery tests**

Test required startup transitions, `Running -> Recovering` on runtime error/EOS/video stall, `Recovering -> DiscoveringDevices`, `Running -> Stopping` on signal result, audio failure to video-only fallback, MJPEG failure falling through to H.264, all profiles failed causing recovery, infinite retry policy, and forbidden validation causing startup failure policy.

- [ ] **Step 2: Verify RED**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: FAIL because app/signal APIs do not exist.

- [ ] **Step 3: Implement signal and pure App policy**

Implement signal handler that only stores `true` in the configured atomic. Implement App pure helpers for transition validation, fallback profile order, recovery decisions, and stop decisions.

- [ ] **Step 4: Verify GREEN**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: PASS for all pure tests.

---

### Task 5: PipelineSupervisor, Graph Validator, Bus Loop, And Watchdog

**Files:**
- Create: `src/gst/GstDeleters.hpp`
- Modify: `src/gst/PipelineValidator.hpp`
- Modify: `src/gst/PipelineValidator.cpp`
- Create: `src/gst/PipelineSupervisor.hpp`
- Create: `src/gst/PipelineSupervisor.cpp`

**Interfaces:**
- Produces: `enum class ProfileRunResult { StartupFailed, RuntimeError, EOS, VideoStall, StoppedBySignal };`
- Produces: `ProfileRunResult PipelineSupervisor::runProfile(const PipelineProfile&, const std::string&);`
- Produces: `ValidationResult validatePipelineGraph(GstElement* pipeline);`

- [ ] **Step 1: Write failing compile coverage**

Add a test include or compile reference that uses `ProfileRunResult` and `PipelineSupervisor` signatures without creating a real pipeline.

- [ ] **Step 2: Verify RED**

Run: `cmake --build build`

Expected: FAIL because supervisor APIs do not exist.

- [ ] **Step 3: Implement GStreamer RAII and graph validator**

Implement deleters for `GstElement`, `GstBus`, `GstMessage`, `GError`, and GLib strings. Implement graph walk over `GstBin` element factory names using `isForbiddenElementName`.

- [ ] **Step 4: Implement one-profile supervisor lifecycle**

Implement `gst_parse_launch`, graph validation before pad probe and before PLAYING, video parser `src` pad probe, startup state handling with `gst_element_get_state`, bus timed poll, error/warning parsing/freeing, EOS/runtime/video-stall results, LATENCY recalculation, signal stop, and idempotent cleanup to `GST_STATE_NULL`.

- [ ] **Step 5: Verify compile**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: PASS on a machine with GStreamer development packages. On a local machine without GStreamer, record the pkg-config/build blocker and finish source-level validation.

---

### Task 6: Runtime App Loop And CLI Commands

**Files:**
- Modify: `src/app/App.hpp`
- Modify: `src/app/App.cpp`
- Create: `src/main.cpp`

**Interfaces:**
- Produces: `int App::run();`
- Produces CLI modes: `--config`, `--print-default-config`, `--validate-config`, `--print-pipeline`.

- [ ] **Step 1: Write failing CLI-oriented tests**

Add testable helper coverage for print-pipeline generation path: config defaults, four profile strings, string validation, no GStreamer object creation.

- [ ] **Step 2: Verify RED**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: FAIL because CLI helpers/runtime loop are incomplete.

- [ ] **Step 3: Implement App runtime loop**

Implement config logging, GStreamer initialization, state transitions, profile building/string validation, supervisor calls, fallback decisions, recovery sleep, and clean stop exit code.

- [ ] **Step 4: Implement thin main**

Parse CLI arguments, install signal handler for daemon mode, call config APIs, call print/validate/print-pipeline helpers, construct `App`, and return its exit code.

- [ ] **Step 5: Verify GREEN**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: PASS where GStreamer development packages are present.

---

### Task 7: Default Config, systemd, README, And Boundary Tests

**Files:**
- Create: `config/uvc-udp-sender.ini`
- Create: `systemd/uvc-udp-sender.service`
- Create: `README.md`
- Modify: `tests/RecoveryPolicyTests.cpp`

**Interfaces:**
- Produces installable default config matching `renderDefaultConfig()`.
- Produces systemd service from the spec.
- Produces README with build/install/config/systemd/ffplay/failure-matrix/troubleshooting sections.

- [ ] **Step 1: Write failing boundary tests**

Add tests that scan implementation files under `src/` for forbidden direct APIs and scan generated pipeline strings for forbidden media transformation elements.

- [ ] **Step 2: Verify RED**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: FAIL until docs/config files and scan helper expectations are satisfied.

- [ ] **Step 3: Add default config and systemd unit**

Create the exact default INI and the approved `uvc-udp-sender.service`.

- [ ] **Step 4: Add README**

Document project goal, no-transcoding invariant, Debian/Armbian packages, build, config install, systemd install, ffplay command, failure matrix, limitations, and troubleshooting.

- [ ] **Step 5: Verify GREEN**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: PASS where GStreamer development packages are present.

---

### Task 8: Final Verification And Commit

**Files:**
- Modify only files required by verification fixes.

**Interfaces:**
- Produces a committed MVP implementation on branch `codex/uvc-udp-sender-mvp`.

- [ ] **Step 1: Run formatting-free source checks**

Run: `rg -n 'decodebin|jpegdec|avdec_|videoconvert|videoscale|videorate|x264enc|openh264enc|jpegenc|avenc_|audioconvert|audioresample|voaacenc|fdkaacenc|opusenc|lamemp3enc|vorbisenc' src tests CMakeLists.txt`

Expected: only validator forbidden-list definitions and tests contain these strings.

- [ ] **Step 2: Run direct API boundary checks**

Run: `rg -n 'open\\(\"/dev/video|ioctl|mmap|VIDIOC_|snd_pcm_' src tests`

Expected: only boundary tests contain these strings.

- [ ] **Step 3: Run build and CTest**

Run: `cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure`

Expected: PASS on Linux with GStreamer development packages. If local platform lacks GStreamer, capture the exact pkg-config/configure error.

- [ ] **Step 4: Run CLI smoke checks**

Run:

```bash
./build/uvc-udp-sender --print-default-config
./build/uvc-udp-sender --validate-config config/uvc-udp-sender.ini
./build/uvc-udp-sender --print-pipeline config/uvc-udp-sender.ini
```

Expected: exit 0 for each command and printed pipelines contain the four fixed profile names.

- [ ] **Step 5: Commit implementation**

Run:

```bash
git status --short
git add CMakeLists.txt README.md config systemd src tests docs/superpowers/plans/2026-07-02-uvc-udp-sender-daemon.md
git commit -m "feat: implement uvc udp sender daemon mvp"
```

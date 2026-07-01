# uvc-udp-sender-daemon MVP Design

## Overview

Build `uvc-udp-sender-daemon`, a C++20 Linux daemon for Orange Pi Zero 2W that sends one local UDP stream from one USB UVC/UAC camera using GStreamer C API only:

```text
USB UVC/UAC camera -> strict GStreamer passthrough pipeline -> Matroska mux -> one UDP stream to 127.0.0.1:5000
```

The project invariant is strict passthrough. The daemon must not decode, encode, convert, scale, rate-convert, resample, or auto-plug media. If the requested camera/audio mode cannot be represented as MJPEG/H.264 video plus optional raw audio through the allowed pipeline elements, the daemon falls back to the next fixed profile or enters infinite recovery.

## Mandatory Structure

The repository must keep the requested module boundaries:

```text
uvc-udp-sender/
  CMakeLists.txt
  README.md

  config/
    uvc-udp-sender.ini

  systemd/
    uvc-udp-sender.service

  src/
    main.cpp

    app/
      App.cpp
      App.hpp
      AppState.hpp

    config/
      Config.cpp
      Config.hpp
      IniParser.cpp
      IniParser.hpp

    gst/
      GstDeleters.hpp
      PipelineProfile.hpp
      PipelineDescriptionBuilder.cpp
      PipelineDescriptionBuilder.hpp
      PipelineValidator.cpp
      PipelineValidator.hpp
      PipelineSupervisor.cpp
      PipelineSupervisor.hpp

    log/
      Logger.cpp
      Logger.hpp

    util/
      SignalHandler.cpp
      SignalHandler.hpp
      StringUtils.cpp
      StringUtils.hpp

  tests/
    test_main.cpp
    ConfigTests.cpp
    PipelineDescriptionBuilderTests.cpp
    PipelineValidatorTests.cpp
    StateMachineTests.cpp
    RecoveryPolicyTests.cpp
```

Small helper files may be added only when they contain real implementation and preserve the listed ownership boundaries. The final scaffold must keep the listed responsibilities isolated and must not merge away `PipelineDescriptionBuilder`, `PipelineValidator`, `PipelineSupervisor`, config parsing, state machine, recovery logic, CLI commands, CTest, systemd, or README.

## Architecture

`main.cpp` stays thin. It parses CLI intent, installs signal handling, loads and validates config through `config/`, and hands daemon execution to `App`.

`app/` owns top-level orchestration, state transitions, fixed profile ordering, profile fallback, and infinite recovery. `App` decides whether to try the next profile, degrade to video-only, sleep/recover, or exit on signal. It does not perform driver-level probing.

`config/` owns typed config structs, embedded defaults, INI parsing, default config rendering, and fatal config validation. Field-level validation must not be duplicated in `main.cpp`.

`gst/PipelineProfile` defines only the four fixed MVP profiles:

```text
mjpeg-audio
mjpeg-video-only
h264-audio
h264-video-only
```

The default attempt order is exactly:

```text
1. mjpeg-audio
2. mjpeg-video-only
3. h264-audio
4. h264-video-only
```

`video.preferred_codecs` is validated as containing only `mjpeg` and/or `h264`, but for this MVP it must not introduce arbitrary profile generation or change the four-profile output set.

`gst/PipelineDescriptionBuilder` only renders known safe strict-passthrough pipeline strings from typed config. It must not accept arbitrary element injection and must not add decoders, encoders, converters, resamplers, or auto-plugging elements.

`gst/PipelineValidator` enforces the no-transcoding invariant at string level and graph level.

`gst/PipelineSupervisor` owns one selected profile lifecycle: create, graph-validate, install watchdog probe, start, monitor bus, detect terminal runtime events, stop, and cleanup. It must not decide fallback order and must not repair pipelines by adding elements.

`log/` owns structured stdout/stderr logging.

`util/` owns signal handling and small helpers.

## State Machine

Implement the exact states:

```cpp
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
```

Required transitions:

```text
NotInitialized -> Initializing

Initializing -> DiscoveringDevices
Initializing -> FatalError on invalid config or fatal initialization error

DiscoveringDevices -> BuildingPipeline
DiscoveringDevices -> Recovering if video source cannot be attempted

BuildingPipeline -> StartingPipeline if pipeline description is built and string validation passes
BuildingPipeline -> Recovering if pipeline description cannot be built or string validation fails
BuildingPipeline -> FatalError only on invalid config

StartingPipeline -> Running if PLAYING succeeds or acceptable async startup begins/completes
StartingPipeline -> Recovering on startup error or timeout

Running -> Recovering on GST_MESSAGE_ERROR
Running -> Recovering on GST_MESSAGE_EOS
Running -> Recovering on video stall
Running -> Stopping on SIGTERM/SIGINT

Recovering -> DiscoveringDevices after retry_interval_ms

Stopping -> set pipeline GST_STATE_NULL -> cleanup -> exit 0
```

`DiscoveringDevices` is a logical state only. Do not implement `/dev/video*` scanning, `open`, `ioctl`, `mmap`, `VIDIOC_*`, `snd_pcm_*`, ALSA calls, V4L2 calls, or driver-level probing. Device availability is inferred only by attempting strict GStreamer profiles and observing startup or negotiation failure. The configured video device path may only be passed as `v4l2src device=/dev/video0`.

## Config And CLI

The default config is embedded in code and stored at `config/uvc-udp-sender.ini`. These should match exactly unless README documents a deliberate difference. README and systemd reference `/etc/uvc-udp-sender.ini`.

CLI:

```text
uvc-udp-sender --config /etc/uvc-udp-sender.ini
uvc-udp-sender --print-default-config
uvc-udp-sender --validate-config /etc/uvc-udp-sender.ini
uvc-udp-sender --print-pipeline /etc/uvc-udp-sender.ini
```

`--print-default-config` prints the embedded default INI and exits 0.

`--validate-config` parses and validates the selected file, exits 0 if valid, and exits non-zero if invalid.

`--print-pipeline` must not create GStreamer objects and must not call `gst_parse_launch`. It only loads config, validates config, builds the four profile strings, runs string-level no-transcoding validation, prints profile names and pipeline strings, and exits 0/non-zero.

Normal daemon startup may use embedded defaults if the config path is missing and should log a warning. Explicitly invalid config exits non-zero. `--validate-config` on an invalid file exits non-zero.

Fatal config validation rejects:

```text
strict_passthrough=false
any allow_* value set to true
stream.mux not exactly matroska
video.preferred_codecs containing anything other than mjpeg and/or h264
empty host
port outside 1..65535
width <= 0
height <= 0
fps <= 0
retry_interval_ms <= 0
startup_timeout_ms <= 0
udp_chunk_min <= 0
udp_chunk_max <= 0
udp_chunk_min > udp_chunk_max
watchdog timeouts <= 0 when watchdog is enabled
audio rate <= 0
audio channels outside 1 or 2
```

`audio.required=false` is accepted. Optional audio runtime failure is not fatal; `App` falls back to video-only.

## Pipeline Generation

Generated pipelines must contain only passthrough-safe elements:

```text
v4l2src
alsasrc
capsfilter via inline caps
jpegparse
h264parse
queue
matroskamux
rndbuffersize
udpsink
identity is allowed by the source brief, but the MVP profile strings will not use it
```

Important elements must be named in generated strings so the supervisor can find them:

```text
v4l2src name=video_src
jpegparse name=video_parser
h264parse name=video_parser
alsasrc name=audio_src
matroskamux name=mux
udpsink name=udp_sink
```

MJPEG profiles use `image/jpeg,width=<width>,height=<height>,framerate=<fps>/1`, `jpegparse name=video_parser`, and a leaky downstream queue before `mux.`.

H.264 profiles use `video/x-h264,width=<width>,height=<height>,framerate=<fps>/1`, `h264parse name=video_parser config-interval=-1`, `video/x-h264,stream-format=avc,alignment=au`, and a leaky downstream queue before `mux.`.

Audio profiles use raw audio only:

```text
alsasrc name=audio_src device=<device> do-timestamp=true !
  audio/x-raw,rate=<rate>,channels=<channels> !
  queue ... ! mux.
```

No profile may include audio encoders, audio decoders, `audioconvert`, or `audioresample`.

The output stream is one UDP stream:

```text
matroskamux name=mux streamable=true offset-to-zero=true min-cluster-duration=0 !
rndbuffersize min=<udp_chunk_min> max=<udp_chunk_max> !
udpsink name=udp_sink host=<host> port=<port> sync=<sync> async=<async>
```

For MVP the receiver is external, usually `ffplay`; receiver absence is not a sender error.

## No-Transcoding Enforcement

The validator rejects forbidden exact elements and obvious forbidden families:

```text
decodebin
decodebin3
uridecodebin
jpegdec
avdec_*
videoconvert
videoscale
videorate
x264enc
openh264enc
v4l2h264enc
jpegenc
avenc_*
omx* encoder/decoder families
vaapi* encoder/decoder families
audioconvert
audioresample
voaacenc
fdkaacenc
opusenc
lamemp3enc
vorbisenc
```

The validator must not reject safe elements such as `v4l2src`, `alsasrc`, `jpegparse`, `h264parse`, `queue`, `matroskamux`, `rndbuffersize`, or `udpsink`.

String-level validation runs before runtime creation. It parses GStreamer-ish element tokens around `!`, whitespace, and element property boundaries so it catches real element names and avoids accidental substrings inside property values.

Graph-level validation runs inside `PipelineSupervisor` after `gst_parse_launch` and before pad-probe installation or `GST_STATE_PLAYING`. It walks `GstBin`, checks element factory names as the source of truth, and rejects forbidden factories. On graph validation failure, `runProfile` returns `StartupFailed`.

If validation fails, CLI mode exits non-zero. Runtime mode treats it as a profile startup failure; `App` may fall back to the next fixed profile or enter recovery. No component may repair a pipeline by adding forbidden elements.

## Pipeline Supervisor

Use the MVP supervisor API:

```cpp
enum class ProfileRunResult {
    StartupFailed,
    RuntimeError,
    EOS,
    VideoStall,
    StoppedBySignal
};

ProfileRunResult runProfile(
    const PipelineProfile& profile,
    const std::string& pipelineDescription
);
```

`runProfile` creates one pipeline, graph-validates it, installs the video watchdog probe on `video_parser` static `src` pad, starts the pipeline, monitors bus/stall/signal events, and returns only when a terminal result occurs. `Started` is only a log event/state transition, not a terminal return value.

For `GST_STATE_CHANGE_ASYNC`, call `gst_element_get_state` with `startup_timeout_ms`. Treat `SUCCESS` and acceptable live-source async completion as startup success. Timeout or failure returns `StartupFailed`.

Initialize `last_video_buffer_at` right before starting the pipeline. The stream is considered healthy only after the first video buffer arrives. If no first buffer arrives within `video_stall_timeout_ms`, return `VideoStall` or `StartupFailed`, and log the reason clearly.

The bus loop uses `gst_bus_timed_pop_filtered` with `bus_poll_timeout_ms` and handles:

```text
GST_MESSAGE_ERROR
GST_MESSAGE_WARNING
GST_MESSAGE_EOS
GST_MESSAGE_STATE_CHANGED
GST_MESSAGE_STREAM_START
GST_MESSAGE_LATENCY
```

`ERROR` returns `RuntimeError`. `EOS` returns `EOS`. Signal stop returns `StoppedBySignal`. On `LATENCY`, call `gst_bin_recalculate_latency` if the pipeline is a `GstBin`; otherwise log the event.

The video pad probe only updates a timestamp. It must not map, copy, decode, inspect, or parse buffer payloads. If state is running and no video buffer arrives within `video_stall_timeout_ms`, log video stall, set the pipeline to `GST_STATE_NULL`, clean up, and return `VideoStall`. Audio stall does not terminate a stream while video continues.

Cleanup must be idempotent. `runProfile` may set the pipeline to `GST_STATE_NULL` before returning, and `App` may call cleanup defensively. Double cleanup must not crash. Bus messages are always unref'd after handling. `GError` and debug strings from error/warning parsing are freed. Old pipeline objects are never reused after `StartupFailed`, `RuntimeError`, `EOS`, or `VideoStall`.

## Recovery Policy

`App` owns all fallback and recovery decisions:

```text
audio profile startup failure -> matching video-only profile
MJPEG profile failure -> H.264 profile
all startup profiles fail -> Recovering -> sleep retry_interval_ms -> retry from mjpeg-audio
RuntimeError/EOS/VideoStall -> Recovering -> sleep retry_interval_ms -> retry from mjpeg-audio
SIGTERM/SIGINT -> Stopping -> cleanup -> exit 0
```

Recovery is infinite. Do not implement a max retry count. Do not reuse old pipelines after errors.

Recovery algorithm:

```text
1. log recovery reason
2. ensure pipeline is GST_STATE_NULL
3. wait for state transition or timeout where applicable
4. unref bus
5. unref pipeline
6. reset runtime counters
7. sleep retry_interval_ms
8. try profiles again from the beginning
```

## Signal Handling

Handle `SIGTERM` and `SIGINT`. The signal handler only does:

```cpp
stop_requested.store(true);
```

The main loop and supervisor observe the flag and perform clean shutdown outside the signal handler.

## Logging

Logs are line-oriented structured text with:

```text
UTC timestamp
level
state
key/value fields
message
```

Normal lifecycle logs go to stdout. Fatal config and runtime errors go to stderr. State transitions are logged when `logging.print_state_transitions=true`.

Logs must include:

```text
config path
strict_passthrough=true
selected profile
full pipeline description when enabled
UDP host/port
state transitions
GStreamer warnings/errors
audio enabled/disabled
audio fallback reason
profile failure reason
recovery start/end and recovery sleep
video stall
SIGTERM/SIGINT clean shutdown
```

## Tests

Use CTest with a small in-repo C++ test harness and no external test framework. Tests must not require a real camera.

Required test files:

```text
tests/test_main.cpp
tests/ConfigTests.cpp
tests/PipelineDescriptionBuilderTests.cpp
tests/PipelineValidatorTests.cpp
tests/StateMachineTests.cpp
tests/RecoveryPolicyTests.cpp
```

Config tests cover defaults, missing config fallback, invalid port, invalid fps, strict passthrough rejection, allow flags rejection, audio resample rejection, `audio.required=false`, chunk bounds, watchdog bounds, audio channel bounds, and codec validation.

Builder tests cover all four profile strings, required safe elements, named important elements, caps, Matroska mux, UDP host/port, raw audio only, and absence of forbidden elements.

Validator tests reject decoders, encoders, converters, resamplers, `decodebin`, `videoconvert`, `audioconvert`, `audioresample`, and the forbidden families. They accept `v4l2src`, `alsasrc`, `jpegparse`, `h264parse`, `queue`, `matroskamux`, `rndbuffersize`, and `udpsink`.

State machine tests cover the required state transitions, including runtime error, EOS, video stall, retry transition, and SIGTERM/SIGINT stop.

Recovery policy tests cover audio failure falling back to video-only, video failure leading to recovery after all profiles fail, infinite retry policy, forbidden element preventing startup, and sink/port/runtime failure not killing the external process.

Boundary-scanning tests scan implementation files, not README/config/systemd prose, for forbidden direct APIs:

```text
open("/dev/video"
ioctl
mmap
VIDIOC_
snd_pcm_
```

It is allowed for docs/config to contain `/dev/video0` because it is a valid `v4l2src device` property.

## Build And Packaging

CMake requirements:

```text
C++20
pkg-config
gstreamer-1.0
gstreamer-app-1.0 is not required for the MVP unless a real GStreamer App API use is introduced
CTest enabled
main executable
test executable
```

GStreamer must be found through system packages/pkg-config. Do not use FetchContent for GStreamer.

Provide `systemd/uvc-udp-sender.service`:

```ini
[Unit]
Description=UVC UDP Sender Daemon
After=network.target sound.target

[Service]
Type=simple
ExecStart=/usr/local/bin/uvc-udp-sender --config /etc/uvc-udp-sender.ini
Restart=always
RestartSec=5
StartLimitIntervalSec=0
TimeoutStopSec=10
KillSignal=SIGTERM
User=root
WorkingDirectory=/var/lib/uvc-udp-sender
StandardOutput=journal
StandardError=journal

[Install]
WantedBy=multi-user.target
```

Keep `User=root` for MVP and do not add aggressive sandboxing that may break camera/audio access.

README must include project goal, strict no-transcoding rule, build instructions, runtime config, systemd install steps, ffplay receiver command, known limitations, troubleshooting, and the failure matrix.

README must explicitly state:

```text
This daemon is a strict passthrough sender.
It will not transcode video.
It will not encode audio.
It will not convert or resample audio.
It will not fix unsupported camera modes by adding decoders or encoders.
If camera does not provide MJPEG/H.264 at requested resolution/fps, daemon will retry instead of transcoding.
If audio cannot be muxed as raw audio, daemon will run video-only.
```

README ffplay command:

```bash
ffplay \
  -fflags nobuffer \
  -flags low_delay \
  -framedrop \
  -f matroska \
  'udp://@:5000?fifo_size=1000000&overrun_nonfatal=1'
```

## Hard Boundaries

Do not implement:

```text
LED/GPIO
HTTP API
Web UI
Docker
multi-camera support
direct V4L2 code
direct ALSA code
manual frame reading
manual UDP socket code
video encoding
video decoding
audio encoding
audio conversion
audio resampling
port owner killing
```

Do implement:

```text
GStreamer-only sender daemon
strict passthrough validation
one UDP stream
Matroska mux
MJPEG/H.264 passthrough
optional raw audio passthrough
video-only fallback
infinite recovery loop
GstBus supervision
video stall watchdog
systemd service
tests
README
```

## Acceptance Criteria

The MVP is complete when:

```text
1. Project builds with CMake on Linux.
2. C++20 is enabled.
3. GStreamer is connected through pkg-config.
4. Binary starts with default config.
5. Binary logs strict_passthrough=true.
6. Binary can print generated pipeline profiles.
7. MJPEG pipeline contains no forbidden elements.
8. H.264 pipeline contains no forbidden elements.
9. Validator rejects forbidden elements.
10. Tests run through CTest.
11. systemd service file exists.
12. If camera is absent, daemon does not crash and retries every 5 seconds.
13. If audio is absent, daemon can start video-only.
14. If GStreamer ERROR happens, daemon sets pipeline to GST_STATE_NULL and rebuilds it.
15. If EOS happens, daemon rebuilds pipeline.
16. If video stall happens, daemon rebuilds pipeline.
17. SIGTERM causes clean shutdown with exit code 0.
18. No direct V4L2/ALSA API calls exist in source code.
19. No encoders/decoders/converters/resamplers exist in generated pipeline.
20. README contains build/run/systemd/ffplay instructions.
```

## Implementation Order

Follow this order:

```text
1. CMake skeleton.
2. Config structs.
3. INI parser.
4. Logger.
5. PipelineProfile enum/struct.
6. PipelineDescriptionBuilder.
7. String-level PipelineValidator.
8. Tests for config/builder/validator.
9. SignalHandler.
10. AppState enum and basic state machine.
11. PipelineSupervisor with GStreamer init/start/stop.
12. GstBus handling.
13. Gst graph-level validator.
14. Recovery loop.
15. Video stall watchdog via pad probe.
16. CLI commands.
17. systemd unit.
18. README.
19. Final cleanup and CTest verification.
```

# uvc-udp-sender-daemon

`uvc-udp-sender-daemon` is a C++20 Linux daemon for Orange Pi Zero 2W. It exposes one TCP server stream from a USB UVC/UAC camera through a strict GStreamer passthrough pipeline:

```text
USB UVC/UAC camera -> GStreamer passthrough -> matroskamux -> TCP listener 0.0.0.0:5000
```

Receivers connect to the sender, for example `tcp://<sender-ip>:5000`. The sender does not know or configure receiver IP addresses.

This daemon is a strict passthrough sender.
It will not transcode video.
It will not encode audio.
It will not convert or resample audio.
It will not fix unsupported camera modes by adding decoders or encoders.
If camera does not provide MJPEG/H.264 at requested resolution/fps, daemon will retry instead of transcoding.
If audio cannot be muxed as raw audio, daemon will run video-only.

## No-Transcoding Rule

The generated profiles use only passthrough-safe GStreamer elements such as `v4l2src`, `alsasrc`, caps, `jpegparse`, `h264parse`, `queue`, `matroskamux`, and `tcpserversink`.

Forbidden media-transform elements include decoders, encoders, converters, resamplers, `decodebin`, `videoconvert`, `audioconvert`, and `audioresample`. If one appears in a generated pipeline string or a created GStreamer graph, startup is rejected.

## Build

Install Debian/Armbian packages:

```bash
sudo apt install -y \
  build-essential \
  cmake \
  pkg-config \
  libgstreamer1.0-dev \
  libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-tools \
  gstreamer1.0-plugins-good \
  gstreamer1.0-plugins-bad \
  gstreamer1.0-alsa
```

Build and test:

```bash
cmake -S . -B build -DUVC_SENDER_REQUIRE_GSTREAMER=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

For local pure C++ test development on a machine without GStreamer development packages, omit `-DUVC_SENDER_REQUIRE_GSTREAMER=ON`. Runtime media startup will report `StartupFailed` in that build.

## Runtime Config

Install the example config:

```bash
sudo install -m 0644 config/uvc-udp-sender.ini /etc/uvc-udp-sender.ini
```

Default stream listener:

```text
tcp-server on 0.0.0.0:5000
```

Default video request:

```text
/dev/video0, MJPEG/H.264, 1920x1080, 30 fps
```

Default audio request:

```text
audio.device=auto, paired USB ALSA capture device for configured video.device, raw audio, 32000 Hz, 2 channels, optional
```

In `auto` mode the daemon resolves the ALSA capture device paired with the configured UVC video node through sysfs, then renders a strict `hw:CARD=...,DEV=...` `alsasrc` device. It does not use `plughw`, `audioconvert`, or `audioresample`.

## CLI

```bash
uvc-udp-sender --config /etc/uvc-udp-sender.ini
uvc-udp-sender --print-default-config
uvc-udp-sender --validate-config /etc/uvc-udp-sender.ini
uvc-udp-sender --print-pipeline /etc/uvc-udp-sender.ini
```

`--print-pipeline` loads and validates config, generates the four fixed strict profiles, runs string-level no-transcoding validation, prints the profile names and pipeline strings, and exits. It does not create GStreamer runtime objects.

## systemd

Install binary and service:

```bash
sudo install -m 0755 build/uvc-udp-sender /usr/local/bin/uvc-udp-sender
sudo install -m 0644 systemd/uvc-udp-sender.service /etc/systemd/system/uvc-udp-sender.service
sudo mkdir -p /var/lib/uvc-udp-sender
sudo systemctl daemon-reload
sudo systemctl enable --now uvc-udp-sender.service
```

View logs:

```bash
journalctl -u uvc-udp-sender.service -f
```

The MVP service runs as `root` to avoid camera/audio permission surprises on embedded boards.

## ffplay Client

Run a client separately. Replace `<sender-ip>` with the Orange Pi address:

```bash
ffplay \
  -fflags nobuffer \
  -flags low_delay \
  -framedrop \
  -f matroska \
  tcp://<sender-ip>:5000
```

Example:

```bash
ffplay -f matroska tcp://192.168.1.42:5000
```

The daemon listens on the configured host/port. Client absence does not require a receiver address in the sender config.

## Failure matrix

| Condition | Expected behavior |
| --- | --- |
| Camera absent at boot | No crash; retry forever every 5 seconds |
| Camera unplugged while running | GStreamer error or video stall triggers cleanup and recovery |
| Camera replugged | Daemon eventually starts streaming again |
| Audio absent | Try audio profile, then run matching video-only profile |
| Audio negotiation failed | Run video-only; do not add audio conversion/resampling |
| MJPEG caps failed | Try H.264 passthrough profiles |
| H.264 caps failed | Enter recovery after all fixed profiles fail |
| Receiver absent | Keep listening on the configured TCP port |
| Forbidden element appears | Reject before startup |
| PLAYING but no video buffers | Watchdog triggers recovery |
| Process crashes | systemd restarts the daemon |

## Troubleshooting

Print the generated strict profiles:

```bash
uvc-udp-sender --print-pipeline /etc/uvc-udp-sender.ini
```

Validate config:

```bash
uvc-udp-sender --validate-config /etc/uvc-udp-sender.ini
```

Check camera modes without changing this daemon:

```bash
gst-device-monitor-1.0 Video/Source
```

Check ALSA capture devices if audio does not start:

```bash
arecord -l
arecord -L
```

If auto pairing cannot find the USB audio function, set an explicit strict hardware device in `/etc/uvc-udp-sender.ini`:

```ini
[audio]
device=hw:CARD=Webcam,DEV=0
```

For the tested Logitech C922, the strict raw capture caps are `audio/x-raw,format=S16LE,rate=32000,channels=2`. The daemon configures `rate=32000` and `channels=2` by default so audio can run without `audioresample` or `audioconvert`.

If the camera does not provide MJPEG or H.264 at the configured dimensions and frame rate, change the config to a supported passthrough mode. Do not add decoders, encoders, converters, or resamplers to the daemon.

## Known Limitations

- One camera only.
- One TCP listener only.
- Clients connect to `tcp://<sender-ip>:5000`.
- No receiver control.
- No RTSP or multicast.
- No HTTP API, Web UI, GPIO, Docker, or multi-camera support.
- No direct V4L2/ALSA calls.
- No media transforms.

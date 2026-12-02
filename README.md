# WiBox Media

Custom firmware for the Fermax WiBox GK7102S intercom. It replaces the vendor
cloud/app workflow with a local SIP media daemon so the doorphone can be used
from a SIP client and Home Assistant.

![Fermax WiBox GK7102S hardware](docs/img/wibox-hardware.webp)

The firmware provides:

- SIP audio calls with PCMA RTP;
- optional H.264 D1 video from the main encoder;
- on-demand JPEG snapshots published to Home Assistant;
- DTMF `#`, MQTT door unlock and optional Fermax F1 auxiliary relay trigger;
- Home Assistant discovery over MQTT;
- Prometheus metrics;
- firmware update checks and installs from Home Assistant or the WiBox shell.

The runtime binary is `/usr/bin/wibox-media-daemon`.

![WiBox Home Assistant device](docs/img/homeassistant.png)

## Credits

This project builds on prior reverse engineering work:

- [`duhow/wibox`](https://github.com/duhow/wibox) for the original WiBox
  firmware patching, installation and recovery groundwork.
- [`Conclusio/wibox-audio`](https://github.com/Conclusio/wibox-audio) for the
  tracing work and audio bridge that made the direct audio integration possible.

## Current Release

<!-- x-release-please-start-version -->
[v0.18.1](https://github.com/segator/wibox-media/releases/latest) <!-- x-release-please-version -->
<!-- x-release-please-end -->

```bash
VERSION="v0.18.1"  # x-release-please-version
wget -O wibox-media.img "https://github.com/segator/wibox-media/releases/download/${VERSION}/wibox-media-${VERSION}.img"
```

Run that command on your computer, not on the stock WiBox. The stock WiBox
`wget` cannot download GitHub HTTPS release assets. For first installation,
download the image on your computer and transfer it to the WiBox with `nc` as
shown in [Getting Started](docs/getting_started.md).

You do not need to build from source unless you are developing the firmware.

## Supported Devices

Tested WiBox stock firmware:

- `V500.R001.A103.00.G0021.B007`
- `V500.R001.A103.00.G0021.B010`

`V500.R001.A103.00.G0021.B013` blocks telnet, so first access requires serial.
Newer versions should also be treated as serial-only until proven otherwise.

## User Journey

1. Read [Getting Started](docs/getting_started.md) before touching a stock
   device. It covers access, backup, first flash and first boot. A new WiBox can
   be configured without serial after flashing: join its temporary
   `IDS7938XXXX` access point with the Device ID printed on the label, then open
   `http://192.168.111.1/`.
2. If telnet is unavailable or the device does not boot, use
   [Serial TTL](docs/serial_ttl.md) and [Recovery](docs/recovery.md).
3. After first boot, configure `/mnt/mtd/sip_media.conf` for SIP, MQTT,
   optional video, Prometheus and firmware updates.
4. Add the discovered MQTT device in Home Assistant. Normal daily control is
   through Home Assistant: media state, open door, take snapshot,
   video enable/disable and firmware update buttons.
   For an Apple Home doorbell instead of a SIP client, follow
   [HomeKit via Scrypted](docs/homekit_scrypted.md).
5. If real doorbell calls do not arrive but manual `DING` tests work, check the
   call-forward LED and PB2/VDS address programming in
   [Doorbell Call Troubleshooting](docs/getting_started.md#10-doorbell-call-troubleshooting).
6. Future updates should use [Firmware Updates](docs/updates.md). The WiBox
   includes its own HTTPS-capable updater because stock `wget` cannot download
   GitHub release assets.

To change an existing WiFi network, hold the physical WiFi button for at least
five seconds. A blinking blue status LED means the setup access point and web
page are ready. Saved credentials that temporarily fail are retried rather than
automatically switching the device into AP mode.

## Configuration Summary

Persistent config lives at:

```text
/mnt/mtd/sip_media.conf
```

The firmware creates this file from the packaged defaults when it is missing.
For a typical installation, the values that need changing are the SIP target
and MQTT broker credentials:

```ini
outgoing_call_target=sip:1000@192.168.0.31:5060
mqtt_host=192.168.0.203
mqtt_user=wibox
mqtt_pass=change-me
```

The complete packaged configuration and its defaults are documented in
[Runtime](docs/sip_media.md). The most relevant fresh-install defaults are
`video_enabled=0`, `rtsp_enabled=0`, `video_bitrate_kbps=4096`,
`sip_outgoing_call_enabled=1`, `outgoing_call_timeout=60` and
`ring_snapshot_delay_ms=2000`.

`sip_outgoing_call_enabled=0` keeps Home Assistant `media_state=ringing`
notifications on doorbell press but skips the automatic outgoing SIP INVITE.
`outgoing_call_timeout` controls how long the ring/call attempt may stay in
`ringing` before returning to `idle`, regardless of whether the SIP INVITE is
enabled.

`video_enabled` is the global video capability flag for installations with a
camera path; when it is off, SIP and RTSP run audio-only. The file provides boot
defaults. The Home Assistant controls for video, RTSP, video bitrate, outgoing
SIP enablement, SIP target, call timeout and ring snapshot delay publish retained
MQTT overrides that take priority after startup.

Video resolution is fixed to the validated D1 `688x576` capture mode. Optional
encoder tuning, bounded diagnostic recording and RTSP authentication settings
are listed in [Runtime](docs/sip_media.md); they are not all exposed as Home
Assistant controls. Diagnostic recording is disabled by default and its default
path is `/tmp/wibox-last-call.h264`. Do not point it at persistent flash.

RTSP can be enabled with `rtsp_enabled=1`; it exposes
`rtsp://<wibox-ip>:8554/live`. With `video_enabled=1` it serves H.264 D1 video
plus PCMA audio; with `video_enabled=0` it serves audio-only. Optional Basic
auth is configured with `rtsp_auth_user` and `rtsp_auth_pass`. SIP calls attach
to the same audio/video runtime while RTSP clients remain connected. When
RTSP/SIP video is already active, snapshots are taken from the secondary MJPEG
stream at `352x288` so the D1 H.264 stream can continue uninterrupted.

## Runtime Model

At boot, `run.sh` initializes hardware, WiFi and SSH, runs a short Sofia warmup
for the video subsystem, then starts `wibox-media-daemon` under
`app_watchdog.sh`.

The daemon owns:

- `/dev/ttySGK1` intercom serial events and commands;
- SIP signaling and call lifecycle;
- direct GADI audio hardware;
- D1 H.264 video worker lifecycle;
- MQTT/Home Assistant discovery and state;
- firmware update checks and install requests;
- Prometheus `/metrics` on port `9617` by default.

Sofia is still required once per boot as a hardware warmup. It is not required
per call.

## Documentation

- [Getting Started](docs/getting_started.md): stock-to-custom install path.
- [Recovery](docs/recovery.md): SSH, shell and U-Boot recovery paths.
- [Serial TTL](docs/serial_ttl.md): wiring and U-Boot entry.
- [Runtime](docs/sip_media.md): SIP, media, MQTT, local test API and metrics.
- [HomeKit via Scrypted](docs/homekit_scrypted.md): alternative to the SIP
  route; Apple Home doorbell with live video, talk-back and door lock.
- [Firmware Updates](docs/updates.md): Home Assistant and terminal update flow.
- [Architecture](docs/architecture.md): current boot/runtime layout.
- [Hardware Reference](docs/system.md): flash layout, boot notes and serial
  devices.
- [UART Codes](docs/codes.md): known `/dev/ttySGK1` frames.
- [D1 Video Capture](docs/d1_video_capture.md): low-level H.264 capture notes.

Reverse-engineering logs remain in `research/` for contributors; they are not
needed for normal installation.

## Development

Build and verify locally:

```bash
make docker
make build
make verify
```

Useful development commands:

```bash
make build-media       # rebuild wibox-media-daemon and firmware_update
make verify-image      # inspect release/latest contents
make deploy-runtime    # upload current daemon to /tmp on a running WiBox
make verify-device     # verify runtime + MQTT against a running WiBox
make device-status     # show runtime status and recent logs
```

See [Development](docs/development.md) for build details and release notes.

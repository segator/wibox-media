<h1 align="center">WiBox Media</h1>

<p align="center">
  <strong>Local, cloud-free firmware for the Fermax WiBox video intercom.</strong><br>
  Doorbell notifications, live video, two-way audio and door opening on your own
  network: in Apple Home through Scrypted, or with any SIP client and Home Assistant.
</p>

<p align="center">
  <a href="https://github.com/segator/wibox-media/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/segator/wibox-media?sort=semver"></a>
  <a href="https://github.com/segator/wibox-media/actions/workflows/firmware.yml"><img alt="Firmware build" src="https://github.com/segator/wibox-media/actions/workflows/firmware.yml/badge.svg"></a>
  <a href="https://github.com/segator/wibox-media/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/segator/wibox-media/actions/workflows/ci.yml/badge.svg"></a>
  <a href="LICENSE"><img alt="License: GPL-3.0" src="https://img.shields.io/github/license/segator/wibox-media"></a>
</p>

<p align="center">
  <img src="docs/img/wibox-hardware.webp" alt="Fermax WiBox GK7102S" width="420">
</p>

WiBox Media replaces the vendor cloud and app on the Fermax WiBox (GK7102S) with
a local daemon. The WiBox stays part of the building intercom, next to the
indoor monitor, and your own clients talk to it on the LAN. No Fermax account or
cloud service is involved.

For Apple users, the recommended route is **Apple Home through
[Scrypted](https://www.scrypted.app/)**. The WiBox becomes a native HomeKit
doorbell, and your Apple home hub (Apple TV or HomePod) carries notifications,
video and talk-back when you are away. Nothing in your home has to be reachable
from the internet, and people are invited in the Home app instead of getting SIP
accounts.

## Choose Your Route

| | Apple Home via Scrypted | SIP + Home Assistant |
|---|---|---|
| Ring | Doorbell notification with a snapshot on iPhone, iPad, Mac and Apple Watch | SIP call to a PBX or softphone; MQTT state for automations |
| Video and talk | HomeKit live view, two-way audio, optional HomeKit Secure Video clips | SIP audio and video; RTSP for go2rtc and Frigate |
| Door | HomeKit lock, behind Face ID or the passcode | Home Assistant button or DTMF `#` |
| Away from home | Through the Apple home hub; no VPN, port forward, STUN or TURN | Needs a reachable PBX (VPN or TURN) |
| Users | Invited in the Home app | SIP extensions |
| Guide | [HomeKit Via Scrypted](docs/homekit_scrypted.md) | [Runtime](docs/sip_media.md) |

Both routes run on the same firmware and can share one MQTT broker.

## Features

- **Doorbell**: ring detection on the building bus, ring state and correlated
  call events over MQTT, an automatic snapshot on every ring.
- **Video**: H.264 D1 (688x576) for SIP and RTSP (Scrypted, go2rtc, Frigate,
  VLC), a status overlay that tells the idle blue picture apart from the live
  camera, the street camera on demand and an optional hall camera switch.
- **Audio**: two-way PCMA audio over SIP, plus an ONVIF RTSP backchannel for
  go2rtc.
- **Door**: open from Home Assistant, HomeKit or DTMF `#`; F1 auxiliary output.
- **Home Assistant**: MQTT discovery with no manual setup; every setting is an
  entity, grouped into the WiBox device and its SIP, Video and Maintenance
  sub-devices.
- **Shared-bus safety**: the building line opens only for a ring, a call or an
  explicit request; incoming calls can require a recent ring, and only allowed
  hosts may use SIP.
- **Operations**: over-the-air updates from Home Assistant with verified
  downloads and flash read-back, a hardware watchdog, health checks, Prometheus
  metrics and VDS address read/write.

<p align="center">
  <img src="docs/img/homeassistant.png" alt="The WiBox device page in Home Assistant" width="720"><br>
  <sub>The WiBox in Home Assistant: door, cameras and snapshot on the main device;
  settings on the SIP, Video and Maintenance sub-devices.</sub>
</p>

## Quick Start

1. **Download** the latest image on your computer:

   <!-- x-release-please-start-version -->
   [v0.18.1](https://github.com/segator/wibox-media/releases/latest) <!-- x-release-please-version -->
   <!-- x-release-please-end -->

   ```bash
   VERSION="v0.18.1"  # x-release-please-version
   wget -O wibox-media.img "https://github.com/segator/wibox-media/releases/download/${VERSION}/wibox-media-${VERSION}.img"
   ```

   The stock WiBox cannot download it itself: its `wget` has no HTTPS support.
2. **Install** it by following [Getting Started](docs/getting_started.md): shell
   access, a full flash backup, then the first flash. Stock B013 needs serial.
3. **Join WiFi**: connect to the WiBox's `IDS7938XXXX` access point (the password
   is the Device ID on the label) and open `http://192.168.111.1/`.
4. **Connect MQTT** in `/mnt/mtd/sip_media.conf`; the WiBox then appears in Home
   Assistant.
5. **Pick a route**: [HomeKit Via Scrypted](docs/homekit_scrypted.md) or
   [SIP](docs/sip_media.md).

Later updates are one button in Home Assistant (**Firmware Update Install**);
see [Firmware Updates](docs/updates.md).

## Supported Devices

Fermax WiBox GK7102S, tested on these stock firmware versions:

- `V500.R001.A103.00.G0021.B007`
- `V500.R001.A103.00.G0021.B010`
- `V500.R001.A103.00.G0021.B013` (no telnet, so first access is over serial)

Treat newer stock versions as serial-only until proven otherwise. On serial-only
devices the U-Boot method in [Recovery](docs/recovery.md) is the most
predictable first install.

## Documentation

Install and recover:

- [Getting Started](docs/getting_started.md): stock-to-custom install path.
- [Recovery](docs/recovery.md): SSH, shell and U-Boot recovery.
- [Serial TTL](docs/serial_ttl.md): wiring and U-Boot entry.
- [Default Credentials](docs/credentials.md): default accounts and how to change
  the root password.
- [Stock Firmware Reference](docs/stock_firmware.md): stock B013 partitions,
  services, backups and how to restore stock `/usr`.

Use:

- [HomeKit Via Scrypted](docs/homekit_scrypted.md): Apple Home doorbell with
  live video, talk-back, door lock and the street and hall cameras.
- [Runtime](docs/sip_media.md): configuration, SIP, RTSP, cameras, MQTT topics,
  metrics and the local test API.
- [Firmware Updates](docs/updates.md): Home Assistant and terminal updates,
  updates from a fork, upgrade notes.

Reference:

- [Architecture](docs/architecture.md): boot and runtime layout.
- [Hardware Reference](docs/system.md): flash layout, boot notes and serial
  devices.
- [UART Codes](docs/codes.md): known `/dev/ttySGK1` frames.
- [The VDS Bus](docs/vds-bus.md): addressing, pairing and why the line must be
  open for audio and video.
- [Coexistence](docs/coexistence.md): sharing the bus with the original monitor.
- [D1 Video Capture](docs/d1_video_capture.md): low-level H.264 capture notes.
- [Development](docs/development.md): build image, local builds, tests and
  releases.

Reverse-engineering logs live in `research/` for contributors; normal
installation does not need them.

## Development

```bash
make docker
make build
make verify
```

`make build` produces `release/latest`. [Development](docs/development.md)
covers the build image, device development (`make deploy-runtime` runs a new
daemon from `/tmp` without flashing) and the release flow.

## Credits

This project builds on prior reverse engineering work:

- [`duhow/wibox`](https://github.com/duhow/wibox) for the original WiBox
  firmware patching, installation and recovery groundwork.
- [`Conclusio/wibox-audio`](https://github.com/Conclusio/wibox-audio) for the
  tracing work and audio bridge that made the direct audio integration possible.
- [`cmos486/wibox-media`](https://github.com/cmos486/wibox-media) for the RTSP
  audio backchannel and go2rtc interop, a deep-review batch of fixes, VDS
  address handling, audio health and the VDS bus and coexistence findings.

## License

GPL-3.0. See [LICENSE](LICENSE).

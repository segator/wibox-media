# Firmware Updates

This page covers updates after the custom firmware is already installed. For a
stock device, use [Getting Started](getting_started.md).

## What Runs On The WiBox

The image includes `/usr/bin/firmware_update`, a small HTTPS-capable updater for
the WiBox. It exists because the stock `wget` cannot download GitHub release
assets over HTTPS.

The updater:

- reads `/mnt/mtd/sip_media.conf`;
- queries the latest GitHub release from `firmware_update_repo`;
- downloads `wibox-media-${VERSION}.img` to `/tmp/update.img`;
- downloads `MD5SUMS`;
- verifies the downloaded image against `MD5SUMS` (the `SHA256SUMS` file of a
  release is for people, the updater does not read it) and checks that it is a
  cramfs image that fits `mtd4`;
- stops the media daemon and unmounts `/usr`;
- erases and writes `/dev/mtd4` through the MTD character device;
- verifies flashed bytes against the expected MD5;
- reboots when verification succeeds.

Do not use `dd` to `/dev/mtdblock4` for routine automatic updates. The updater
uses the MTD character device because block-device writes can appear valid
before reboot and still leave corrupted cramfs blocks afterwards. In
particular, `dd` through `mtdblock4` can lose the last partial 64 KiB erase
block of the image ([#57](https://github.com/segator/wibox-media/issues/57)).
The updater erases every erase block the image touches, writes through
`/dev/mtd4` and checks the MD5 by reading `/dev/mtd4` back, so it is not
affected and needs no padding.

## Upgrading From v0.18.x

- If another host calls the WiBox (Scrypted talk-back, a softphone) and the
  WiBox does not call out (`sip_outgoing_call_enabled=0`), set **SIP Allowed
  Peers** to that host's IP before or right after upgrading. Otherwise its calls
  get `403`, and the log says why. With outgoing SIP on and the PBX in
  `outgoing_call_target` as the caller, nothing changes.
- For HomeKit via Scrypted, set **SIP Incoming Requires Ring Within** to `90000`
  and **SIP Incoming Blocked After Hang-up** to `10000`.
- The developer simulated `DING` no longer opens the panel line by default.
- Boot telnet starts only if Dropbear fails, or when `/mnt/mtd/telnet_enabled`
  exists.
- The weekly Saturday 03:15 reboot is kept; change it in
  `/mnt/mtd/reboot_schedule`.
- The **Call Hang Up on Door Unlock** switch works from Home Assistant. In
  v0.18.x its command topic was not subscribed.
- Release images are padded with `0xff` to a 64 KiB multiple plus one spare
  64 KiB block, so a first-install `dd` cannot lose the end of the image
  (upstream issue #57). The published MD5 covers the padded file.

## Configuration

In `/mnt/mtd/sip_media.conf`:

```ini
firmware_update_enabled=1
firmware_update_repo=segator/wibox-media
```

`firmware_update_enabled` defaults to `1`. Set it to `0` to disable update
entities in MQTT/Home Assistant.

`firmware_update_repo` must be `owner/repo`. The default points to this project.
It can also be set from Home Assistant (`Firmware Update Repository`); the
repository must then exist on GitHub (`firmware_update --repo-exists
owner/repo` exits 0 when found, 3 when not found, 1 on any other error).

## Updates From A Fork

To follow a fork's releases instead of this project's, set **Firmware Update
Repository** in Home Assistant (Maintenance device) to the fork, for example
`your-user/wibox-media`. The value is saved to `sip_media.conf` and an update
check runs right away. Invalid or nonexistent repositories are rejected and the
previous value stays. Set it back to `segator/wibox-media` to return.

The fork must publish releases the same way: a `vX.Y.Z` tag with
`wibox-media-vX.Y.Z.img` and `MD5SUMS` attached. The repository's Firmware
workflow builds and attaches them when a release is published. Release Please
opens release PRs with `RELEASE_PLEASE_TOKEN` when that secret exists, and with
the workflow's `GITHUB_TOKEN` otherwise. GitHub does not start other workflows
for a release created with `GITHUB_TOKEN`, so in that case the release has no
image until you run the Firmware workflow on the tag yourself:

```sh
gh workflow run firmware.yml --ref vX.Y.Z -f tag=vX.Y.Z -f upload_to_release=true
```

The updater only reads the latest release's tag, so until the image is attached
devices already report the new version. An install attempt then fails at the
download step, before anything is flashed.

## Home Assistant

When firmware updates are enabled, the daemon publishes:

- `Firmware Update Available`: `ON` when GitHub has a newer release.
- `Firmware Update Version`: latest remote release tag.
- `Firmware Update Refresh`: checks GitHub immediately.
- `Firmware Update Install`: launches `/usr/bin/firmware_update`.

Install button availability topic:

```text
wibox/<device_id>/firmware/update/install/availability
```

It is `online` only when an update is available and no install is already in
progress.

When Home Assistant sends an install request, the daemon immediately publishes
the install button as `offline` and ignores duplicate install requests while the
updater runs. The normal successful path is a verified flash followed by reboot.
The updater runs in a separate session with standard input connected to
`/dev/null`; this is required because OTA preparation deliberately stops the
launching daemon and closes its logging pseudo-terminal.

The daemon checks for updates at startup and roughly once per day. Press
`Firmware Update Refresh` after publishing a release if you want Home Assistant
to show it immediately.

## Terminal Usage

Check status:

```sh
/usr/bin/firmware_update --status
```

Example:

```text
repo=segator/wibox-media
local_version=v0.5.1
remote_version=v0.5.1
available=0
image_url=https://github.com/segator/wibox-media/releases/download/v0.5.1/wibox-media-v0.5.1.img
```

Install latest release:

```sh
/usr/bin/firmware_update
```

Force reinstall current release:

```sh
/usr/bin/firmware_update --force
```

Download only:

```sh
/usr/bin/firmware_update --output /tmp/update.img
```

Install an image already present on the WiBox:

```sh
/usr/bin/firmware_update --image /tmp/update.img --expected-md5 0123456789abcdef0123456789abcdef
```

The file must be a cramfs image (magic and `Compressed ROMFS` signature, with a
superblock size not larger than the file) of at most `0x00b10000` bytes, the
`mtd4` size. Trailing padding, such as the `0xff` fill of release images or a
full-partition dump, is accepted. Before erasing `mtd4` the updater locks its
memory (`mlockall`), because its own binary and TLS libraries live in `/usr`;
if that fails it stops without touching flash.

Skip reboot after flashing, for controlled tests only:

```sh
/usr/bin/firmware_update --no-reboot
```

With `--no-reboot` the WiBox keeps running without `/usr` and without the
media daemon until the next boot, because both were stopped for the flash. It
can drop off the network (the WiFi scripts live in `/usr`) until it is
rebooted or power-cycled.

Run it from SSH in its own session so it survives the daemon being stopped and
the SSH session closing:

```sh
setsid /usr/bin/firmware_update </dev/null >/tmp/firmware_update.log 2>&1 &
```

## Troubleshooting

Log:

```text
/tmp/firmware_update.log
```

`/tmp` is tmpfs, so the log disappears after reboot.

After an update:

```sh
cat /usr/etc/wibox-release
dmesg | grep -i -E 'cramfs|decompress|error'
tail -80 /var/log/wibox-media-daemon.log
```

If the WiBox does not boot cleanly, follow [Recovery](recovery.md).

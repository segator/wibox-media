# Getting Started

This guide is the stock-to-custom install path for a WiBox GK7102S.

The first installation is different from later updates:

- stock firmware normally has telnet or serial, not SSH;
- stock `wget` cannot download GitHub HTTPS release assets;
- WiFi can be preconfigured before flashing or entered through the temporary
  provisioning access point after the first custom boot.

## 1. Check The Stock Firmware

Tested stock firmware versions:

- `V500.R001.A103.00.G0021.B007`
- `V500.R001.A103.00.G0021.B010`
- `V500.R001.A103.00.G0021.B013` (serial only; tested with `v0.18.1`)

Known caveat:

- `V500.R001.A103.00.G0021.B013` blocks telnet: its stock `/usr/run.sh` has
  `telnetd` commented out. Use serial for B013 or newer.

If you have B007/B010 and telnet works, serial is not required for the first
install. If telnet does not work, use [Serial TTL](serial_ttl.md).

Partition layout, stock services and the differences between the stock and
custom `/usr` are in [Stock Firmware Reference](stock_firmware.md).

## 2. Get A Shell

Use one of these paths:

- Telnet on B007/B010 when available. Log in as `root` / `qv2008`.
- Serial shell when telnet is unavailable. On earlier stock firmware the
  console offers a `login:` prompt (`root` / `qv2008`). On stock B013
  (observed 2026-12) the console shows the vendor Sofia log stream and CLI;
  type `shell` and press Enter to get `/var #`. If Sofia asks for a login, it
  is `root` / `aszeno`.
- U-Boot recovery only when Linux does not boot far enough to provide a shell.

For serial wiring and terminal settings, read [Serial TTL](serial_ttl.md).
For dead-boot recovery, read [Recovery](recovery.md). Default accounts are
listed in [Default Credentials](credentials.md).

If the stock device has no Wi-Fi connection (`ifconfig wlan0` shows no address
and the console repeats `DHCP:send raw packet, failed!`), the `nc` steps below
cannot reach your computer. Either connect it with the vendor app first, or
create `/mnt/mtd/wpa_supplicant.conf` as shown in
[Optional manual configuration](#optional-manual-configuration) and start
`wpa_supplicant`/`udhcpc` on `wlan0` by hand, or use the U-Boot-only install
in [Recovery](recovery.md#4-u-boot-recovery), which needs no network.

## 3. Back Up Factory Flash

Keep a copy of every MTD partition before flashing. At minimum, preserve
`mtd4`, the factory `/usr` cramfs image.

On your computer, run this from a directory where you want to store the backup:

```bash
for i in $(seq 0 6); do
  echo "waiting for mtd${i}"
  nc -l -p 8888 > "mtd${i}.img"
done
```

On the WiBox shell:

```sh
PC_IP=192.168.1.100
for i in $(seq 0 6); do
  dd if=/dev/mtd${i} bs=4096 | nc "${PC_IP}" 8888
  sleep 1
done
```

Replace `192.168.1.100` with your computer's IP on the same network.

The listener syntax above is GNU/traditional netcat. macOS and other BSD
`nc` builds reject `-p` together with `-l`; use `nc -l 8888` instead. Start
the computer loop before the WiBox loop; if a listener starts late, every file
is shifted by one index.

Check the result before flashing anything: the seven files must be 262,144,
65,536, 1,966,080, 2,293,760, 11,599,872, 524,288 and 65,536 bytes, and
`mtd4.img` must start with the cramfs magic `45 3d cd 28`. The
[Stock Firmware Reference](stock_firmware.md#back-up-the-stock-firmware)
describes how to recognise each partition. Keep the backup private: `mtd5`
holds vendor cloud credentials and Wi-Fi settings.

## 4. Configure Persistent WiFi

### First setup without serial

You do not need to create a WiFi file manually. If
`/mnt/mtd/wpa_supplicant.conf` is absent, the first custom boot automatically
starts the provisioning access point:

1. Wait for the status LED to blink blue. The normal boot and Sofia hardware
   warmup can take about one minute.
2. Join `IDS7938XXXX`, where `XXXX` is the last four characters of the WiBox
   Device ID.
3. Use the full 12-character Device ID printed on the WiBox label as the access
   point password.
4. Open `http://192.168.111.1/` in a browser. Disable mobile data temporarily if
   the phone avoids WiFi networks without Internet access.
5. Enter the destination network name and WPA/WPA2 password, then select
   **Save and restart**.
6. The LED turns green briefly, the access point disappears and the WiBox
   restarts in station mode. Find its new address in the router's DHCP leases.
   Dropbear SSH starts after the network transition.

### Reconfigure an installed WiBox

Hold the physical WiFi button for at least five seconds. When the request is
accepted, the WiFi LED turns off and the WiBox reboots into the same provisioning
access point. The existing credentials are preserved until **Save and restart**
successfully replaces them. **Return to saved Wi-Fi** leaves them unchanged and
restarts in station mode.

An unavailable router or an incorrect saved password does not automatically
force AP mode or a reboot. The WiBox stays in station mode and retries
association and DHCP; this avoids stranding a working installation after a
temporary router outage. Use the physical button when you intentionally need
to reconfigure it.

### Optional manual configuration

For a preconfigured first boot or serial recovery, create
`/mnt/mtd/wpa_supplicant.conf` on the WiBox:

```ini
ctrl_interface=/var/run/wpa_supplicant
ap_scan=1

network={
        ssid="YOUR_WIFI_NAME"
        psk="YOUR_WIFI_PASSWORD"
        scan_ssid=1
        key_mgmt=WPA-PSK
}
```

## 5. Get The Firmware Image

On your computer, download the latest GitHub Release image:

```bash
VERSION="v0.18.1"  # x-release-please-version
wget -O wibox-media.img "https://github.com/segator/wibox-media/releases/download/${VERSION}/wibox-media-${VERSION}.img"
```

Do not run this on the stock WiBox. Its `wget` cannot download GitHub HTTPS
release assets. The next step transfers the already-downloaded image from your
computer to the WiBox with `nc`.

To install a fork's release, replace `segator/wibox-media` with the fork. To
keep receiving its updates afterwards, see
[Updates From A Fork](updates.md#updates-from-a-fork).

To build locally instead:

```bash
make docker
make build
```

Local builds write the image to `release/latest`.

## 6. Install The First Custom Image

There are two ways to write the first image. Both were used on a B013 unit.

- **U-Boot over serial** ([Recovery](recovery.md#4-u-boot-recovery)): slower
  (about 8 minutes of YMODEM transfer), needs no network, and every step is
  checked with `crc32`. Recommended when you already have a serial adapter
  connected, which is always the case on B013.
- **`dd` from the stock Linux shell** (below): fast, but needs network and the
  padding step.

### Why the image must be padded for `dd`

Corrected (applies to every stock version): earlier versions of this guide
wrote the unpadded image. The loss described below depends on the image size,
not on the stock version; it was reported on stock B011 and reproduced on
stock B013.

Stock firmware has no `flashcp` or `flash_eraseall`, so the image is written
with `dd` to `/dev/mtdblock4`. That block device caches one 64 KiB erase block
at a time and writes it out when a write moves on to the next block. The last,
partially written block apparently stays in the cache (`/usr` is still mounted
from the same device) and is lost at reboot, so an image whose size is not a
multiple of 64 KiB loses its tail: `v0.18.1` (4,988,928 bytes) lost its final 8 KiB, and the device booted
with `Error -3 while decompressing!` and segfaults
([#57](https://github.com/segator/wibox-media/issues/57)). The checksum of
`/tmp/update.img` and even a read back through `/dev/mtdblock4` still look
correct, because they come from the cache.

Padding the image with `0xff` until it reaches past the next 64 KiB boundary
makes `dd` push every block that contains image data to flash; only padding is
left in the cache. Reading `/dev/mtd4` (the character device) shows what is
really in flash.

### Transfer and write

On your computer, pad the image, note its size and checksums, and serve it:

```bash
SIZE=$(wc -c < wibox-media.img)
PADDED=$(( (SIZE / 65536 + 2) * 65536 ))
cp wibox-media.img wibox-media-padded.img
head -c $(( PADDED - SIZE )) /dev/zero | LC_ALL=C tr '\0' '\377' >> wibox-media-padded.img
echo "${SIZE}"
md5sum wibox-media.img wibox-media-padded.img    # macOS: md5
nc -l -p 8888 < wibox-media-padded.img           # macOS/BSD nc: nc -l 8888
```

On the WiBox shell:

```sh
PC_IP=192.168.1.100
SIZE=4988928   # byte size of the unpadded image, printed above
nc "${PC_IP}" 8888 > /tmp/update.img
md5sum /tmp/update.img
dd if=/tmp/update.img of=/dev/mtdblock4 bs=4096
sync
fsync /dev/mtdblock4
dd if=/dev/mtd4 bs=4096 count=$(( SIZE / 4096 )) | md5sum
reboot
```

Confirm that the MD5 of `/tmp/update.img` matches the padded file on your
computer before writing flash, and that the `/dev/mtd4` read-back matches the
MD5 of the unpadded image before rebooting. If the read-back does not match,
expect a corrupted `/usr` on the next boot and continue with U-Boot recovery.

If you are installing from a serial shell without network, use the U-Boot
method in [Recovery](recovery.md#4-u-boot-recovery).

## 7. First Boot

After the custom image boots:

- SSH should be available through Dropbear.
- The default password remains the device root password (`root` / `qv2008`)
  unless you bind a custom `/mnt/mtd/passwd`. Change it as described in
  [Default Credentials](credentials.md#change-the-root-password).
- The serial console keeps auto-logging in as root.
- `/mnt/mtd/sip_media.conf` is created from `/etc/sip_media.conf.default` if it
  does not already exist.
- `wibox-media-daemon` starts under `app_watchdog.sh`.

Check the release metadata:

```sh
cat /usr/etc/wibox-release
```

Check the daemon log:

```sh
tail -80 /var/log/wibox-media-daemon.log
```

## 8. Configure Runtime

Edit:

```text
/mnt/mtd/sip_media.conf
```

Important options:

```ini
sip_outgoing_call_enabled=1
outgoing_call_target=sip:1000@192.168.0.31:5060
mqtt_enabled=1
mqtt_host=192.0.2.20
mqtt_user=wibox
mqtt_pass=change-me
firmware_update_enabled=1
prometheus_enabled=1
```

The SIP settings above are for the SIP route (the WiBox calls a PBX or SIP
client when someone rings). For Apple Home through Scrypted, outgoing SIP stays
off and the Scrypted host is the allowed SIP peer; see
[HomeKit Via Scrypted](homekit_scrypted.md#51-wibox). Most of these settings
can also be changed later from Home Assistant.

Fresh installations default to audio-only: `video_enabled=0` and
`rtsp_enabled=0`. Enable video from Home Assistant when the doorphone has a
camera path. Enable RTSP only when you want a persistent Frigate/go2rtc/VLC
stream. With `rtsp_enabled=1` and `video_enabled=0`, RTSP stays audio-only; with
both enabled, RTSP serves H.264 D1 video plus PCMA audio. Raise
`video_bitrate_kbps` for less blocky video if your WiFi and SIP client can
handle the extra RTP bandwidth. `ring_snapshot_delay_ms` controls how long the
daemon waits after a physical ring before taking the automatic snapshot.

Without retained MQTT commands or file overrides, the built-in defaults are
`video_enabled=0`, `rtsp_enabled=0`, `video_bitrate_kbps=4096`,
`video_gop_n=25`, `video_idr_interval=1`, `video_brc_mode=0`,
`video_rtsp_periodic_idr_ms=0`, `outgoing_call_timeout=60` and
`ring_snapshot_delay_ms=2000`. These keys may be kept in the config file as boot
defaults, but the Home Assistant entities publish retained MQTT command values
for their exposed controls. Those retained values are replayed after reboot and
take priority over the file.
Resolution is intentionally not configurable yet; D1 `688x576` is the only
validated video mode.

`video_recording_enabled=0` is the safe default; at 4096 kbps, 30 seconds is
roughly 15 MiB and should only be written to `/tmp` if explicitly enabled for
testing.

Optional RTSP test stream:

```ini
rtsp_enabled=1
rtsp_port=8554
rtsp_auth_user=
rtsp_auth_pass=
```

The URL is `rtsp://<wibox-ip>:8554/live`. It serves RTP over RTSP/TCP
interleaved with PCMA audio, and H.264 video when `video_enabled=1`. SIP calls
attach to the same audio/video runtime while RTSP clients remain connected.
When video is enabled and no panel call is active, clients may see a blue/static
frame until the outside panel video path is opened by a ring or `START_CALL`.

Reboot after editing persistent config:

```sh
reboot
```

## 9. Home Assistant

When MQTT is configured, the daemon publishes Home Assistant discovery. The
device page groups the entities by `entity_category`, and related settings
share a name prefix (`SIP …`, `Call …`, `Video …`, `Audio …`, `Hall Camera …`, `Street Camera …`,
`VDS …`, `Developer …`, `Firmware …`) so they sort together:

| Section | Entities |
| --- | --- |
| Controls | `Open Door`, `F1 Function`, `Take Snapshot`, `Show Hall Camera` (only with the hall camera enabled), `Show Street Camera` |
| Sensors | `Media State` (`idle`, `ringing`, `established`), `Door Unlocked` pulse, `Snapshot` image |
| Configuration | `SIP Allowed Peers`, `SIP Incoming Calls Enabled`, `SIP Incoming Requires Ring Within`, `SIP Incoming Blocked After Hang-up`, `SIP Outgoing Call Enabled`, `SIP Outgoing Call Target`, `SIP Outgoing Call Timeout`, `Call Forward Enabled`, `Call Hang Up on Door Unlock`, `Call Hang Up Delay After Door Unlock`, `Video Enabled`, `Video Bitrate`, `Video RTSP Enabled`, `Video RTSP Viewers Open Intercom Line`, `Video RTSP Intercom Line Max Hold`, `Video RTSP Audio Backchannel`, `Video RTSP Backchannel Requires Open Line`, `Audio Silence Recovery`, `Audio Silence Reboot`, `Snapshot Delay After Ring`, `Video Status Overlay`, `Video Status Overlay Connecting Duration`, `Video Status Overlay Idle Text`, `Video Status Overlay Connecting Text`, `Hall Camera Enabled (experimental)`, `Hall Camera Duration`, `Street Camera On Demand Enabled`, `Street Camera On Demand Duration`, `Developer Mode`, `Developer Simulate Ding`, `Developer Simulate Handset Answered`, `Developer Simulated DING Opens Panel`, `VDS Address Read`, `VDS Address Write Armed`, `VDS Address Write`, `Reboot Device`, `Firmware Update Install`, `Firmware Update Refresh`, `Firmware Update Repository` |
| Diagnostic | `Firmware Version`, `Firmware Commit`, `Firmware Build Timestamp`, `Firmware Update Available`, `Firmware Update Version`, `WiFi RSSI`, `Health`, `Health Detail`, `VDS Address`, `Call ID`, `Call Event`, `UART Event` |

The entities are split over four Home Assistant devices. The main device,
`WiBox <id>`, keeps the everyday ones: `Open Door`, `F1 Function`,
`Show Hall Camera`, `Show Street Camera`, `Take Snapshot`, `Media State`,
`Door Unlocked`, `Snapshot` and `Health`. The rest sit on three sub-devices
linked to it (`via_device`), shown under "Connected devices":

| Sub-device | Entities |
| --- | --- |
| `WiBox <id> SIP` | `SIP …`, `Call Forward Enabled`, `Call Hang Up …` |
| `WiBox <id> Video` | `Video …` (RTSP, backchannel, bitrate, status overlay), `Audio Silence …`, `Hall Camera …` and `Street Camera …` settings, `Snapshot Delay After Ring` |
| `WiBox <id> Maintenance` | `Developer …`, `Firmware …` (including `Firmware Update Repository`), `VDS …`, `Reboot Device`, `WiFi RSSI`, `Call ID`, `Call Event`, `UART Event`, `Health Detail` |

The categories above still apply on each device. Only the device changes:
`unique_id`, topics and names stay the same.

`Firmware Update Repository` (Maintenance, configuration) sets
`firmware_update_repo`. It accepts only `owner/repo` (no URL), and the
repository must exist on GitHub (it does not need releases yet). The daemon
asks the GitHub API (`firmware_update --repo-exists`, at most 10 s); a
malformed, unknown (404) or unverifiable value (no network, rate limit, ...)
is rejected and the previous one stays. An accepted value is saved to
`sip_media.conf` and a firmware update check runs at once.

The firmware update entities exist only when firmware updates are enabled.
`VDS Address` is a sensor, and Home Assistant does not allow sensors under
Configuration, so it sits in Diagnostic next to the VDS controls' read-back.
Renaming an entity does not change its `unique_id` or MQTT topics, so entity
IDs that Home Assistant already registered, and the automations that use them,
keep working.

Home Assistant should be the normal control surface after installation.

To answer the door from Apple Home instead of a SIP client, see
[HomeKit via Scrypted](homekit_scrypted.md).

## 10. Doorbell Call Troubleshooting

If Home Assistant/SIP works when you trigger `DING` manually but real visitors
do not generate calls, check the physical WiBox intercom state before debugging
SIP.

The Fermax call-forward/redirect LED must be blue. Green means the physical
call-forward path is disabled, so the WiBox may not receive the outside-panel
call. Press the WiBox forward button or use the Home Assistant
`Call Forward Enabled` switch to toggle it back to blue.

The WiBox also has to be programmed on the VDS bus. If it is not paired with
the installation address, the indoor monitor can still ring while the WiBox sees
no `ALARM_REPORT` frame on `/dev/ttySGK1`. Re-run the Fermax PB2/VDS address
programming flow: put the WiBox in address programming mode with PB2, then press
the corresponding button on the physical indoor monitor so the WiBox stores the
same address.

Check the stored address first: press **VDS Address Read** in Home Assistant
and compare **VDS Address** with the flat's call code (250 means none). If PB2
pairing does not capture an address with your monitor, write it from Home
Assistant instead: turn on **VDS Address Write Armed**, press PB2 five times to
clear the old address, then enter the address in **VDS Address Write**. See
[The VDS Bus](vds-bus.md).

A correctly detected outside-panel call appears in the daemon log as:

```text
UART code received: ALARM_REPORT [FB 11 00 1C]
DING detected from serial alarm
```

`PUSH_STATE_0` / `PUSH_STATE_1` only indicate the call-forward button state.
They are not the doorbell event.

## 11. Future Updates

Do not repeat the first-install `dd` flow for routine upgrades.

Use Home Assistant firmware update buttons or the on-device updater:

```sh
/usr/bin/firmware_update --status
/usr/bin/firmware_update
```

See [Firmware Updates](updates.md).

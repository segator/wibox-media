# Hardware Reference

Reference notes for the WiBox GK7102S hardware and stock boot layout.

## Power

The board is powered from the intercom bus, around 18V DC in the observed
installation. Voltage can drop during physical handset or relay activity. If
the board repeatedly resets during bench work, verify the intercom power path
before debugging software.

## Flash Layout

The device has 16MB SPI flash:

```text
dev:    size      erasesize  name
mtd0:   00040000  00010000   "uboot"
mtd1:   00010000  00010000   "env"
mtd2:   001e0000  00010000   "kernel"
mtd3:   00230000  00010000   "rootfs"
mtd4:   00b10000  00010000   "usr"
mtd5:   00080000  00010000   "mnt"
mtd6:   00010000  00010000   "cfg"
```

Mounted layout:

```text
/dev/root      /      squashfs  read-only
/dev/mtdblock4 /usr   cramfs    read-only
/dev/mtdblock5 /mnt   jffs2     writable
/dev/mem       /var   ramfs
/dev/mem       /etc   ramfs overlay
/tmp           /tmp   tmpfs
```

Flash offsets, needed for U-Boot `sf` commands:

```text
mtd0 uboot   0x00000000
mtd1 env     0x00040000
mtd2 kernel  0x00050000
mtd3 rootfs  0x00230000
mtd4 usr     0x00460000
mtd5 mnt     0x00f70000
mtd6 cfg     0x00ff0000
```

The flash chip is an `XM25QH128A` (64 KiB erase sectors). Versions and contents
observed on stock B013 are in [Stock Firmware Reference](stock_firmware.md).

Important partitions:

- `mtd4`: `/usr`, the custom firmware image replaces this partition.
- `mtd5`: `/mnt`, persistent user/config data.
- `mtd6`: factory/device identity data.

Release images must fit inside `mtd4` (`0x00b10000`, 11,599,872 bytes).

## Boot Chain

Stock `rcS` mounts the filesystems and then executes:

```text
/usr/run.sh
```

The custom `run.sh`:

- initializes GPIO and LEDs;
- brings up `eth0` as `192.168.1.10`;
- starts Dropbear SSH; root telnet starts only if Dropbear is missing or fails,
  or when `/mnt/mtd/telnet_enabled` exists;
- installs cron jobs, including the periodic reboot from
  `/mnt/mtd/reboot_schedule` (missing/empty: Saturday 03:15, `off`: disabled,
  or a five-field cron schedule such as `30 4 * * 0`);
- loads media, audio, sensor and WiFi kernel modules;
- runs `Sofia_temp.sh` once for video hardware warmup;
- selects station mode or the provisioning AP after warmup;
- retries a configured station without rebooting when the router is unavailable;
- starts `wibox-media-daemon` with `app_watchdog.sh`;
- runs optional `/mnt/mtd/post.sh`.

It also bind-mounts `/mnt/mtd/passwd` over `/etc/passwd` when present (see
[Default Credentials](credentials.md)) and installs these root cron jobs, plus
any lines from optional `/mnt/mtd/crontab`:

```text
15 3 * * 6   reboot                      # weekly, Saturday 03:15
*/10 * * * * /usr/bin/heartbeat.sh       # restart the Wi-Fi station manager if needed
0 * * * *    /sbin/ntpd -q -p pool.ntp.org   # hourly clock sync (cron's PATH lacks /sbin)
* * * * *    dmesg -c | grep -v RTL871X >> /var/messages
```

The clock is also synced once about 60 s after boot, when WiFi is up
(`/sbin/ntpd -q -p pool.ntp.org` in the background from `run.sh`).

## Network Notes

Ethernet is configured as:

```text
eth0 192.168.1.10/24
```

WiFi station configuration is persisted at:

```text
/mnt/mtd/wpa_supplicant.conf
```

If this file is missing, the firmware starts the identity-derived
`IDS7938XXXX` provisioning AP at `192.168.111.1`; its password is the full
12-character Device ID printed on the WiBox label. A configured but unavailable
station is retried indefinitely without rebooting or automatically entering AP
mode. Holding the physical WiFi button for at least five seconds persists
`/mnt/mtd/wifi_ap_requested` and reboots into AP mode while preserving the saved
station credentials.

## Serial Devices

Known serial paths:

```text
/dev/ttySGK1  intercom MCU protocol
ttySGK2       serial console observed on board pads
```

Stock version note: on stock `V500.R001.A103.00.G0021.B013` (observed 2026-12)
the console is `ttySGK0`: the U-Boot `consoledev` variable and the stock
`/etc/inittab` getty both use it. `ttySGK2` comes from the original guide for
earlier stock firmware (`B007`).

See [Serial TTL](serial_ttl.md) for console wiring and U-Boot entry.
See [UART Codes](codes.md) for intercom MCU frames.

## Sofia Notes

The vendor Sofia binary is not used for calls in the custom firmware. It is
still run briefly at boot by `Sofia_temp.sh` because it initializes VI/VENC
state required by the current H.264 D1 capture path.

The goal remains to remove this warmup once the full VI/sensor/encoder
initialization sequence is reproduced.

The Sofia used for the warmup comes from the vendor `/usr` base committed as
`mtd4` in this repository (Sofia built in 2019), not from the device's own
`/usr`. On a B013 device it runs on the B013 kernel and rootfs; see
[Stock Firmware Reference](stock_firmware.md#what-the-custom-firmware-changes).

## Debug Commands

Useful checks on a running WiBox:

```sh
cat /proc/mtd
mount
ifconfig -a
route -n
ps | grep -E 'wibox-media-daemon|Sofia|app_watchdog' | grep -v grep
cat /usr/etc/wibox-release
tail -80 /var/log/wibox-media-daemon.log
```

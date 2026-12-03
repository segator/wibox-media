# Stock Firmware Reference

Reference notes for the vendor firmware that ships on the WiBox GK7102S, what
the custom firmware replaces, and how to back up and restore it.

The facts below were taken from a full flash dump of a WiBox 7938 running
`V500.R001.A103.00.G0021.B013` and from installing WiBox Media `v0.18.1` on that
unit. Other stock builds may differ; compare against your own `/proc/mtd` and
backup before writing flash.

The rest of this project's documentation was written against earlier stock
firmware. Where they differ, both are kept and marked by version.

## Stock Versions Compared

| Topic | Earlier stock (as documented upstream) | Stock B013 (observed 2026-12) |
|-------|----------------------------------------|-------------------------------|
| Source | original [`duhow/wibox`](https://github.com/duhow/wibox) guide (B007, build dated 2019-07-04); this project's `mtd4` base image | flash dump and install on one unit; matches the B013 dump hashes published in `duhow/wibox#14` |
| Telnet | `telnetd &` in stock `/usr/run.sh`; login `root` / `qv2008` | `#telnetd &` commented out; no telnet |
| Serial console | `ttySGK2`; `setenv consoledev 'ttySGK0'` if no output | `consoledev=ttySGK0` already set; inittab getty on `ttySGK0` |
| Console content | Linux `login:` prompt | vendor Sofia log stream and CLI; `shell` gives `/var #`; Sofia login, when asked, `root` / `aszeno` |
| Linux root password | `qv2008` | `qv2008` (hash verified in the B013 rootfs) |
| Partition map | as in [Hardware Reference](system.md#flash-layout) | identical |
| Vendor Sofia | the `mtd4` base in this repository contains a Sofia built 2019-11-30, later than B007's build date; likely B010 (not confirmed) | Sofia built 2022-05-22 (`7938_MPT_QT400_G0021_20220522_V500R001B013.upf`) |
| `/usr` cramfs | 4,173,824 bytes (repository `mtd4`) | 4,235,264 bytes |

## Versions Observed On B013

| Component | Partition | Observed value |
|-----------|-----------|----------------|
| U-Boot | `mtd0` | `U-Boot 2012.10-g16d277b-dirty (May 21 2019) for GK7102S` (the saved `ver` variable still says `2010.06`) |
| Kernel | `mtd2` | ARM zImage, `Linux version 3.4.43-gk ... #18 PREEMPT Mon May 21 2018` |
| Root filesystem | `mtd3` | squashfs 4.0, xz, created 2022-05-22, BusyBox `1.20.2` |
| `/usr` | `mtd4` | cramfs, `0x0040a000` bytes used, vendor `Sofia` built May 2022, OEM code `G0021` |
| Persistent data | `mtd5` | jffs2 mounted on `/mnt` |
| Device identity | `mtd6` | raw data; the 12-character Device ID is at byte offset `324` (`0x144`) |

The SPI flash is an `XM25QH128A` (16 MiB, 64 KiB sectors), as reported by
U-Boot `sf probe`.

## Partition Map

The kernel receives the partition table from the U-Boot `normalboot` command
(`mtdparts=gk_flash:256K(uboot),64K(env),1920K(kernel),2240K(rootfs),11328K(usr),512K(mnt),64K(cfg)`).
Flash offsets are needed for U-Boot `sf` commands:

| MTD | Name | Flash offset | Size | Content | Changed by WiBox Media |
|-----|------|--------------|------|---------|------------------------|
| `mtd0` | `uboot` | `0x00000000` | `0x00040000` | bootloader | no |
| `mtd1` | `env` | `0x00040000` | `0x00010000` | U-Boot environment (CRC32 + `key=value`) | no |
| `mtd2` | `kernel` | `0x00050000` | `0x001e0000` | Linux 3.4.43 zImage | no |
| `mtd3` | `rootfs` | `0x00230000` | `0x00230000` | squashfs `/` | no |
| `mtd4` | `usr` | `0x00460000` | `0x00b10000` | cramfs `/usr` | **replaced** |
| `mtd5` | `mnt` | `0x00f70000` | `0x00080000` | jffs2 `/mnt` | files added under `/mnt/mtd` |
| `mtd6` | `cfg` | `0x00ff0000` | `0x00010000` | Device ID and factory data | read only |

U-Boot environment values relevant to recovery (B013):

```text
bootdelay=1
baudrate=115200
consoledev=ttySGK0
loadaddr=0xC1000000
mem=52M
ipaddr=192.168.1.10
serverip=192.168.1.11
```

There is no `sofia=` variable by default; the custom `run.sh` only skips the
boot Sofia warmup when `sofia=0` is present in the environment.

## Stock Boot And Services

`/etc/inittab` on the stock rootfs starts `/etc/init.d/rcS`, which mounts
`/var` (ramfs), `/usr` (cramfs from `mtdblock4`) and `/mnt` (jffs2 from
`mtdblock5`) and then runs `/usr/run.sh`. The rootfs runs a getty on `ttySGK0`
with auto-login, so Linux itself never asks for a password on serial; the
vendor Sofia console that shares the line may ask for its own login
(`root` / `aszeno`).

The stock B013 `/usr/run.sh`:

- configures `eth0` as `192.168.1.10`;
- has `telnetd` commented out (`#telnetd &`). This is why B013 has no telnet;
  the older `/usr` base used by this project still starts `telnetd`;
- loads the GK drivers, copies Wi-Fi templates to `/var/wifi`, extracts
  `Sofia.lzma` to `/var/Sofia` and starts `system_sofia`;
- finally runs `interDebug /var/Sofia 9527`, which keeps Sofia attached to the
  serial console.

While Sofia runs, the console is flooded with `[CLOUD_API]`, `DHCP` and
`RTL871X` messages and accepts Sofia CLI commands. Type `help` to list them and
`shell` to get a Linux shell (`/var #`). Commands still work while log lines are
interleaved with your typing.

Stock services and data seen in the dump and on the console:

- Sofia logs `SetExtTcpPort TcpPort=34567` (vendor client port);
- cloud client `/usr/cloud/ntsclientcon_goke_static` and its configuration in
  `/mnt/mtd/Config/npc_nts_client_config.ini`;
- vendor configuration, accounts, TLS keys and cloud secrets under
  `/mnt/mtd/Config/` (`Account1`, `Config1`, `secret`, `ssl/servkey.pem`, ...).

Treat a full flash backup as sensitive: `mtd5` contains per-device cloud
credentials and Wi-Fi settings, and `mtd1`/`mtd6` contain device identifiers.

Tools available on the stock shell: BusyBox `dd`, `nc`, `md5sum`, `fsync`,
`mkpasswd`, `cryptpw` and friends. `flashcp`, `flash_eraseall` and `mtd_debug`
are not present, so the only Linux-side flash writer on stock is `dd` to
`/dev/mtdblock4`. See [Getting Started](getting_started.md#6-install-the-first-custom-image)
for the padding it needs.

## What The Custom Firmware Changes

WiBox Media replaces only `mtd4` (`/usr`). U-Boot, the kernel, the stock rootfs
and `mtd6` are not modified, so a stock B013 device keeps its B013 kernel,
rootfs, root password and serial console after installation.

The custom `/usr` is built from the vendor `/usr` image committed as `mtd4` in
this repository, not from the `/usr` of your device. That base differs from the
B013 `/usr`:

| File | Repository base | B013 |
|------|-----------------|------|
| `Sofia.lzma` | Sofia built Nov 2019 | Sofia built May 2022 |
| `run.sh` | starts `telnetd` | `telnetd` commented out |
| `data/config.lua`, `bin/lua/init.lua` | no Alexa option | `SupportAmazonAlexa` option |
| `bin/interDebug`, `bin/e2prom_mac`, `tmp.lzma` | older build | newer build |

The base's `run.sh` is not what runs on WiBox Media: the image installs its own
`run.sh`, which starts telnet only as a fallback when Dropbear fails (see
[Default Credentials](credentials.md)).

All shared libraries (`libssl`, `libcrypto`, `libz`, `libnl`, `libfreetype`)
and Wi-Fi tools are identical. The boot Sofia warmup therefore runs the 2019
Sofia on the B013 kernel and rootfs; on the tested B013 unit this produced
working D1 video, audio and Wi-Fi.

Files the custom firmware may create under `/mnt/mtd`:

```text
sip_media.conf          runtime configuration
wpa_supplicant.conf     Wi-Fi station configuration
wifi_ap_requested       one-shot provisioning AP request
dropbear/               SSH host keys
passwd                  optional root password override
crontab                 optional extra cron entries
post.sh                 optional boot hook
```

The vendor `/mnt/mtd/Config/` tree is left in place.

## Back Up The Stock Firmware

Back up all seven partitions before the first flash. The commands are in
[Getting Started](getting_started.md#3-back-up-factory-flash). Check each file
against `/proc/mtd` before continuing:

| File | Expected size | Expected content |
|------|---------------|------------------|
| `mtd0.img` | 262,144 | starts with U-Boot code; `strings` shows `U-Boot 20...` |
| `mtd1.img` | 65,536 | `arm_freq=` after a 4-byte CRC |
| `mtd2.img` | 1,966,080 | ARM zImage |
| `mtd3.img` | 2,293,760 | starts with `hsqs` |
| `mtd4.img` | 11,599,872 | starts with `45 3d cd 28` and contains `Compressed ROMFS` |
| `mtd5.img` | 524,288 | jffs2 nodes (`85 19`) |
| `mtd6.img` | 65,536 | mostly `0xff` |

A late `nc` listener can shift every file by one index; identify files by
content, not by name. On stock B013 the `/usr` cramfs inside `mtd4.img` is
`0x40a000` (4,235,264) bytes long with CRC32 `3a2ad176`
(MD5 `b496b8018bf2029a9458893f0f14dd13`); the rest of the partition is `0xff`.
The full `mtd4.img` MD5 is `d56c6b9d948f4216efcdb590cec25ce3`. These values,
and the `mtd2`/`mtd3` MD5s `3f630e56a3d31066a38409edac19ab37` and
`5b9d494a882869f44b340d1a8f18f418`, match the B013 dump published in
`duhow/wibox#14`, so they are the same on every B013 unit seen so far.

## Restore The Stock `/usr`

To return to the vendor firmware, write your `mtd4` backup back to the `usr`
partition. Kernel, rootfs and U-Boot were never changed.

First cut the backup to the cramfs size on your computer. The size is stored
little endian in bytes 4-7 of the image (`0x0040a000` on B013). The full
11,599,872-byte dump is larger than the 11 MiB limit of
`/usr/bin/firmware_update`, and the shorter file also makes a serial transfer
faster:

```bash
SIZE=$(python3 -c 'import struct,sys; print(struct.unpack_from("<I", open(sys.argv[1],"rb").read(8), 4)[0])' mtd4.img)
head -c "${SIZE}" mtd4.img > usr-stock.img
md5sum usr-stock.img    # macOS: md5 usr-stock.img
```

From a custom-firmware shell, copy `usr-stock.img` to `/tmp` (for example with
`scp`) and let the updater write it through the MTD character device and verify
it:

```sh
/usr/bin/firmware_update --image /tmp/usr-stock.img --expected-md5 <md5-of-usr-stock.img>
```

From U-Boot, follow [U-Boot Recovery](recovery.md#4-u-boot-recovery) with
`usr-stock.img` as the image and its size for `sf write`, `sf read` and
`crc32`.

Optional clean-up after the stock system boots: remove the WiBox Media files
listed above from `/mnt/mtd`. Stock firmware ignores them.

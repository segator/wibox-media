# Default Credentials

Default accounts and access paths on stock and custom firmware. These are
public defaults; change them on any device reachable by people you do not
trust.

## Summary

Stock behaviour differs between stock versions. "Earlier stock" below is what
the original [`duhow/wibox`](https://github.com/duhow/wibox) guide and this
project's earlier docs describe (`B007`, telnet era). "B013" is what we observed
on stock `V500.R001.A103.00.G0021.B013` in 2026-12, from the device and a full
flash dump.

| Access | Earlier stock (B007/B010) | Stock B013 (observed) | WiBox Media | Where it is defined | How to change |
|--------|---------------------------|-----------------------|-------------|---------------------|---------------|
| Serial console | `ttySGK2` per original guide; Linux `login:` with `root` / `qv2008` | `ttySGK0`; vendor Sofia console, `shell` gives a root shell; some units ask for a Sofia login `root` / `aszeno` | root shell via getty auto-login on the stock rootfs | stock rootfs `/etc/inittab`, stock `/usr/run.sh` (`interDebug`) | not configurable; physical access means root |
| U-Boot | no password | no password, `bootdelay=1` | unchanged | `mtd1` environment | not recommended |
| Linux `root` (telnet, SSH) | `root` / `qv2008` | `root` / `qv2008` (hash in the B013 rootfs verified) | `root` / `qv2008` (rootfs is not modified) | MD5-crypt hash in stock squashfs `/etc/passwd` (`mtd3`) | bind a custom `/mnt/mtd/passwd` (below) |
| Sofia console login | `root` / `aszeno` (original guide) | `root` / `aszeno` reported by B013 users; our unit opened at a `root$` prompt without asking | Sofia only runs for the boot warmup, not on the console | vendor Sofia | n/a |
| Telnet (TCP 23) | on (`telnetd &` in stock `/usr/run.sh`) | off (`#telnetd &`) | off; started only when Dropbear is missing or fails to start, or when `/mnt/mtd/telnet_enabled` exists | `/usr/run.sh` | create or remove `/mnt/mtd/telnet_enabled` |
| SSH (TCP 22) | not available | not available | Dropbear, root password above | `/usr/run.sh`, host keys in `/mnt/mtd/dropbear/` | change the root password |
| Provisioning AP | vendor app pairing | vendor app pairing | SSID `IDS7938XXXX`, WPA2 key = full 12-character Device ID from the label | `ap_start.sh`; ID read from `mtd6` offset `324` | not configurable |
| Provisioning web page | n/a | n/a | `http://192.168.111.1/`, no login (only on the AP) | `/usr/www/wifi` | n/a |
| RTSP | n/a | n/a | no auth by default | `rtsp_auth_user`, `rtsp_auth_pass` in `/mnt/mtd/sip_media.conf` | set both keys |
| SIP (UDP 5060), RTP, Prometheus | n/a | n/a | no auth | [Runtime](sip_media.md#network-endpoints) | restrict with the firewall |
| MQTT | n/a | n/a | client credentials you configure | `mqtt_user`, `mqtt_pass` | edit the config or broker |

`qv2008` is the Linux root password; it was checked against the hash stored in
the B013 rootfs. `aszeno` is not the Linux root password, but the original
guide and B013 users report it as the login of the vendor Sofia console.

The vendor cloud, the Sofia client port (TCP 34567) and the Fermax app account
are outside the scope of this project; WiBox Media does not use them.

## Change The Root Password

The rootfs is read-only squashfs, and `/etc` is a RAM copy at runtime, so the
BusyBox `passwd` command does not survive a reboot. The custom `run.sh`
bind-mounts `/mnt/mtd/passwd` over `/etc/passwd` when that file exists.

On the WiBox (SSH or serial):

```sh
cp /etc/passwd /mnt/mtd/passwd
HASH=$(busybox mkpasswd -m md5 'NEW_PASSWORD')
sed -i "s|^root:[^:]*:|root:${HASH}:|" /mnt/mtd/passwd
head -1 /mnt/mtd/passwd
sync
reboot
```

Alternatively generate the hash on your computer with
`openssl passwd -1 'NEW_PASSWORD'` and paste it into the `sed` command. Keep a
serial adapter available the first time you do this: a broken `/mnt/mtd/passwd`
locks SSH out, but serial still auto-logs in, and `rm /mnt/mtd/passwd` restores
the default.

The development scripts and `Makefile` default to `WIBOX_PASS=qv2008`; pass
`WIBOX_PASS=...` after changing it.

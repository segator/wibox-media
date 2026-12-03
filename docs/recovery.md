# Recovery

Use the least invasive path that still gives you control of the device.

## 1. Running Custom Firmware With SSH

Use this when the WiBox boots, has network, and SSH works.

Check the installed release:

```sh
cat /usr/etc/wibox-release
```

Check whether GitHub has a newer release:

```sh
/usr/bin/firmware_update --status
```

Install the latest release:

```sh
/usr/bin/firmware_update
```

This is the preferred recovery path for a working custom firmware because the
updater downloads over HTTPS, verifies `MD5SUMS`, writes through `/dev/mtd4`,
verifies the flashed bytes, then reboots.

Without SSH, Home Assistant's **Firmware Update Install** button (Maintenance
device) runs the same updater. Use it, for example, on `acseven/wibox-media`
v0.19.0, whose SSH server OpenSSH clients reject with `no matching cipher found.
Their offer: ,hacha20-poly1305@openssh.com,...`. v0.19.1 fixes that
([Development](development.md#base-build-image)).

## 2. Linux Shell With Network

Use this when Linux boots far enough to provide a telnet/serial shell, but the
normal runtime or SSH is broken.

If the shell is a WiBox Media image whose `/usr/bin/firmware_update` still
runs, prefer it: copy the image to `/tmp/update.img` and run
`/usr/bin/firmware_update --image /tmp/update.img --expected-md5 <md5>`. It
writes through `/dev/mtd4` and verifies the flash before rebooting.

Otherwise use `dd`, with the padding described in
[Getting Started](getting_started.md#6-install-the-first-custom-image).

Corrected (applies to every stock version): the earlier version of this page
wrote the unpadded image with `dd` to `/dev/mtdblock4`. That loses the last
partial 64 KiB erase block of any image whose size is not a multiple of
64 KiB; it was reported on stock B011
([#57](https://github.com/segator/wibox-media/issues/57)) and reproduced on
stock B013 with `v0.18.1`. It is a property of the image size and the kernel
`mtdblock` cache, not of a particular stock version.

On your computer, pad the image and serve it:

```bash
SIZE=$(wc -c < wibox-media.img)
PADDED=$(( (SIZE / 65536 + 2) * 65536 ))
cp wibox-media.img wibox-media-padded.img
head -c $(( PADDED - SIZE )) /dev/zero | LC_ALL=C tr '\0' '\377' >> wibox-media-padded.img
md5sum wibox-media.img wibox-media-padded.img    # macOS: md5
echo "${SIZE}"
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

Replace `192.168.1.100` with your computer's IP and `SIZE` with the size of
your image. Confirm the MD5 of `/tmp/update.img` against the padded file
before writing flash. The final check reads `/dev/mtd4`, the MTD character
device, which bypasses the `mtdblock` cache; it must match the MD5 of the
unpadded image. Release images are cramfs images whose size is a multiple of
4096 bytes; if yours is not, use `bs=1 count=${SIZE}` instead. If the check
fails, the next boot will see a corrupted `/usr`; have the serial adapter ready
and use U-Boot recovery.

## 3. Linux Shell Without Network

If Linux boots but the configured network is unusable, hold the physical WiFi
button for at least five seconds. The WiBox reboots into its provisioning AP;
connect to `IDS7938XXXX` using the full 12-character Device ID printed on the
WiBox label as the password, then open `http://192.168.111.1/`. Select **Save
and restart** to replace the credentials or **Return to saved Wi-Fi** to leave
them unchanged. Serial can still repair `/mnt/mtd/wpa_supplicant.conf` directly
when required. The status LED blinks blue for as long as this provisioning AP
is active.

If you cannot transfer a known-good image into `/tmp/update.img`, use U-Boot
recovery instead.

## 4. U-Boot Recovery

Use this when Linux does not boot far enough for a shell.

It is also the most predictable way to do the first install on a serial-only
stock device such as B013: U-Boot writes the flash directly, so the
[`mtdblock` cache problem](https://github.com/segator/wibox-media/issues/57)
cannot occur, and every step can be checked with `crc32`.

Serial console is required. See [Serial TTL](serial_ttl.md) for wiring,
terminal settings and the picocom YMODEM setup. Type one command per line;
pasted multi-line input gets truncated.

The `/usr` partition is `mtd4`:

```text
offset: 0x00460000
size:   0x00b10000
```

### Prepare The Image On Your Computer

Record the image size in hex and its CRC32. U-Boot `crc32` uses the same
CRC-32 as zlib:

```bash
printf 'size=0x%x\n' "$(wc -c < wibox-media.img)"
python3 -c 'import sys,zlib; print("crc32=%08x" % zlib.crc32(open(sys.argv[1],"rb").read()))' wibox-media.img
```

For `wibox-media-v0.18.1.img` this prints `size=0x4c2000` and
`crc32=6e064e0d`. The examples below use those values; substitute yours.

### Write It From U-Boot

The original procedure in this project fills RAM with `0xff`, receives the
image and writes the whole partition:

```sh
mw.b 0xC1000000 ff 00b10000
sf probe
loady 0xC1000000
sf erase 0x00460000 00b10000
sf write 0xC1000000 0x00460000 00b10000
reset
```

It remains valid and does not need padding. The step-by-step variant below,
used on stock B013 (2026-12), adds CRC32 checks of the transfer and of the
flash, and writes only the image length:

1. Power the board and press Enter at `Hit Enter key to stop autoboot`
   (about one second). You get the `GK7102S #` prompt.

2. Optional: check what is in flash now. A matching CRC means `/usr` is
   already intact and there is nothing to reflash.

   ```sh
   sf probe 0
   sf read 0xc1000000 0x460000 0x4c2000
   crc32 0xc1000000 0x4c2000
   ```

3. Receive the image over YMODEM:

   ```sh
   loady 0xc1000000
   ```

   In picocom press `Ctrl+A` `Ctrl+S` and enter the image path. At 115200 baud
   the transfer runs at about 9.8 KB/s, so a 5 MB image takes about 8 minutes.
   U-Boot ends with `## Total Size = 0x004c2000 = 4988928 Bytes`.

4. Check the copy in RAM. Stop here if the CRC does not match.

   ```sh
   crc32 0xc1000000 0x4c2000
   ```

5. Erase the whole `usr` partition, then write the image:

   ```sh
   sf probe 0
   sf erase 0x460000 0xb10000
   sf write 0xc1000000 0x460000 0x4c2000
   ```

   Wait for the prompt after each command. `sf write` prints `Programming`
   and `Verifying` progress.

6. Read the flash back into a different RAM address and check it:

   ```sh
   sf read 0xc2000000 0x460000 0x4c2000
   crc32 0xc2000000 0x4c2000
   ```

7. If the CRC matches, run `boot` (or `reset`).

Because the whole partition is erased first, the bytes after the image stay
`0xff`; with this variant there is no need to pad the image or to write the
full partition length.

The image must fit in `mtd4` (`0x00b10000`, 11,599,872 bytes). Release images
are built to fit this partition and are padded with `0xff` to a 64 KiB multiple
plus one spare 64 KiB block, so a `dd` to `/dev/mtdblock4` cannot lose the end
of the filesystem (upstream issue #57). The on-device updater rejects images
larger than the partition and files that are not cramfs images.

## After Recovery

After booting, verify:

```sh
cat /usr/etc/wibox-release
dmesg | grep -i -E 'cramfs|decompress|error'
tail -80 /var/log/wibox-media-daemon.log
```

`Error -3 while decompressing!`, `bad compressed blocksize` or segfaults of
programs under `/usr` mean the cramfs on `mtd4` is corrupted. Reflash from
U-Boot and verify the CRC.

If WiFi does not come up, check:

```sh
cat /mnt/mtd/wpa_supplicant.conf
ifconfig -a
route -n
```

## Return To Stock Firmware

Only `mtd4` is replaced by WiBox Media. Write your factory `mtd4` backup back
with the same procedures; see
[Stock Firmware Reference](stock_firmware.md#restore-the-stock-usr).

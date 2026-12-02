# Serial TTL

Use a USB-to-TTL adapter for console access when telnet is unavailable or when
the device needs recovery.

## Terminal

Use `picocom` or `minicom` at `115200` baud, 8N1, with hardware flow control
off:

```bash
picocom -b 115200 /dev/ttyUSB0
```

or:

```bash
minicom -s
```

On macOS the adapter usually appears as `/dev/cu.usbserial-*`; use the `cu.`
device, not `tty.`. Exit picocom with `Ctrl+A` then `Ctrl+X`.

For [U-Boot recovery](recovery.md#4-u-boot-recovery), start picocom with a
YMODEM sender so `Ctrl+A` `Ctrl+S` can upload a file. `sz` comes from `lrzsz`
(`brew install lrzsz` or your distribution package):

```bash
picocom -b 115200 --send-cmd "sz -vv --ymodem" /dev/cu.usbserial-XXXX
```

### Typing Into The Console

The UART drops characters when a long line or several lines are pasted at
once. A truncated U-Boot command such as `sf read 0xc10000` either fails or
operates on the wrong range. Type or paste one command per line and check the
echoed line before pressing Enter. This matters most for `sf erase` and
`sf write`.

## Wiring

The WiBox console is `ttySGK2`.

Stock version note: the `ttySGK2` statement comes from the original
[`duhow/wibox`](https://github.com/duhow/wibox) install guide, written against
earlier stock firmware (`B007`). On stock `V500.R001.A103.00.G0021.B013`
(observed 2026-12), the U-Boot environment already has
`consoledev=ttySGK0` and the stock `/etc/inittab` runs its getty on `ttySGK0`;
the kernel log and shell appeared there without changing anything. If you see
no Linux output after U-Boot, apply the `consoledev` change under
[U-Boot Entry](#u-boot-entry).

Use the board photos below to locate the serial pads before wiring the adapter:

![WiBox board front](img/board.jpg)

![WiBox board back](img/backboard.jpg)

Serial header detail:

![WiBox serial pads](img/serial.jpg)

| WiBox board | USB TTL adapter |
|-------------|-----------------|
| GND         | GND             |
| TX          | RX              |
| RX          | TX              |

## What You See On Stock Firmware

On stock B013 (observed 2026-12) the console is attached to the vendor Sofia
process (`interDebug /var/Sofia 9527` in the stock `/usr/run.sh`) and prints a
continuous stream of `[CLOUD_API]`, `DHCP:send raw packet, failed!` and
`RTL871X` messages. On our unit no Linux login prompt appeared. Press Enter,
type `shell` and press Enter again to get a Linux root shell (`/var #`). Log
lines keep appearing between your commands; they do not affect them. Other
B013 users have been asked for a Sofia login, which is `root` / `aszeno` (see
[Default Credentials](credentials.md)).

On earlier stock firmware (`B007`, per the `duhow/wibox` guide) the console
offered a normal `login:` prompt for `root` / `qv2008`.

On WiBox Media the console has a root shell with auto-login. See
[Default Credentials](credentials.md).

## U-Boot Entry

Power the board and press Enter immediately. U-Boot prints
`Hit Enter key to stop autoboot` and waits about one second (`bootdelay=1`).
The prompt is `GK7102S #`.

If nothing appears on serial during boot, set:

```sh
setenv consoledev 'ttySGK0'
saveenv
reset
```

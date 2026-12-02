# UART codes

Device is `/dev/ttySGK1`.
Direction `in` means read, `out` means write.

All codes start with hex `FB` and end with a CRC code. Sofia app outputs it as `uCrc` with two integer values.
`uCrc` output value is sum of all bytes, and sum of 11 (`xB`) and the data values.

Given code `FB 20 00`, CRC last value = `B + 20 + 00` = `0x2B`.
`uCrc = 326, 43`

In short: `crc = (0x0B + cmd + arg) & 0xFF`. The daemon's TX table in
`src/sip_media/intercom.c` is checked against this rule by `make test-intercom`.

More precisely, the stock binary's frame builder computes the **sum of every
byte modulo 240** (`mov r1, #240` before the modulo call; found by
[cmos486/wibox-media](https://github.com/cmos486/wibox-media)). Because
`0xFB mod 240 = 11`, this equals the short rule whenever `0x0B + cmd + arg` is
below 240, which holds for every fixed command in the TX table. It matters for
large data bytes such as `FB 18 FA` (address 250), whose checksum is `0x2D`.
`intercom_send_frame()` uses the modulo-240 form.

Frames are 4 bytes. The builder also supports a 7-byte form (6 payload bytes
plus CRC), which the stock application never sends.

| Code | Direction | Name | Description |
|------|-----------|------|-------------|
| `FB 00 00 FF` | in | unknown | Unknown, appeared after closing call. |
| `FB 10 00 1B` | out | unknown | Set after rebooting - CRecord::SetMode(2) |
| `FB 10 04 1F` | out | CUart::Start | Makes the MCU report its state (`FB 18 xx`, `FB 16 xx`, `FB 19 xx`). Sent by the **VDS Address Read** button. On an MCU with no address it would store address 4. |
| `FB 10 xx yy` | out | VDS address | Stores address `xx` **only while the MCU holds none** (reports 250); otherwise a status query. Sent only by an armed **VDS Address Write**. See [The VDS Bus](vds-bus.md). |
| `FB 10 5E 79` | out | Unknown | Unknown. Appears after init. |
| `FB 11 00 1C` | in | AlarmReport | Calling at door from the outside. Additional params: ch = 1 |
| `FB 12 01 1E` | out | TRANSFER_CMD_UNLOCK_DOOR | Open the door, relay NO 1. |
| `FB 13 00 1E` | in | HANG_UP 0x00 | Received when door times out without response (30 seconds) |
| `FB 13 01 1F` | in | HANG_UP 0x01 | The MCU **declining the bus**: sent about 1 ms after a `START_CALL` it will not grant, most often because a conversation is up on the original monitor. Not a door opening. See [Coexistence](coexistence.md). |
| `FB 14 00 1F` | out | StopStreamReader | End intercom call. Also ends a street-camera-on-demand hold (timeout, `OFF`, ring). |
| `FB 14 01 20` | in/out | StartStreamReader | Start a door call. Received after call, success? Additional params. chn = 1, stream = 1. Also sent by the opt-in street camera on demand (`camera/main/set`) to open the idle line; see `docs/sip_media.md`. |
| `FB 14 11 30` | in/out | START_CALL_PANEL2 | Open intercom channel 2 ("PANEL2"), decoded from stock Sofia `CUart::OpenDoorBell(chn = 2)`. **Verified on hardware**: when idle the MCU accepts it (echoes the frame), but while channel 1 is open it refuses with `FB 13 01 1F` (HANG_UP_1) and the call ends. In the reference installation no camera is wired to channel 2 (blue picture). The daemon never sends it; incoming frames are only logged. The hall camera uses F1 (`FB 17 xx`). |
| `FB 15 00 20` | out | CallGuard | Action to call guard. |
| `FB 15 03 23` | in | CallGuard_Error_2 | Guardian not available. |
| `FB 16 00 21` | in | MCU_STATE 0x00 | unknown, appears after init |
| `FB 16 01 22` | in | MCU_STATE 0x01 | After clicking button P2 (reset). LED blinks to red. |
| `FB 17 00 22` | out | F1FuncOff | Turn off optional F1 auxiliary relay/function. In the reference installation this returns the video switcher to the street panel. Not echoed by the MCU. |
| `FB 17 01 23` | out | CallF1Func | Turn on optional F1 auxiliary relay/function. This is not the main door opener; Fermax uses F1/F2 for installation-specific extras such as an additional door, lights or lift relay. **Installation-specific**: in the reference installation F1 drives the hall camera video switcher; while F1 is on, the open line shows the hall camera (like holding the indoor monitor's F1 button). Verified: `FB 14 01 20`, ~2 s, `FB 17 01 23`, 5 s, `FB 17 00 22`, `FB 14 00 1F` showed street camera, hall camera, street camera. Not echoed by the MCU. |
| `FB 18 xx yy` | in | SAVE_ADDR | The VDS address the MCU holds (`xx`); 250 (`0xFA`) means none. Reported after `FB 10 04`, after programming and after clearing. Published as **VDS Address** and as the `save_addr` UART event. |
| `FB 19 00 24` | in/out | PUSH_STATE 0x00 | Physical call-forward state off, observed when the WiBox forward button is toggled. Also sent by Sofia `SetPushState(0)`. This is not a doorbell event. |
| `FB 19 01 25` | in/out | PUSH_STATE 0x01 | Physical call-forward state on. Also sent by Sofia `SetPushState(1)`. The daemon sends this once on boot when serial listening is enabled. This is not a doorbell event. |
| `FB 20 00 2B` | in | CMD_RESET | After five short presses (P1 per earlier notes; PB2 on the cmos486 bench, which also clears the VDS address). Triggers Sofia to delete WiFi and reboot. The daemon reboots too, **except while VDS Address Write Armed is on**, so a cleared address can be written. |
| `FB 21 00 2C` | in | STA_TO_AP | Legacy direct station-to-AP request retained for compatible MCU revisions. |
| `FB 23 00 2E` | in | PHYSICAL_HANDSET_ANSWERED 0x00 | Pick the call from physical intercom phone. Additional params: ch = 1 |
| `FB 24 01 30` | in | CMD_DOWN_LONG 0x01 | Physical WiFi long-press stage 1, observed on GK7102S hardware. |
| `FB 24 02 31` | in | CMD_DOWN_LONG 0x02 | Long-press completion, observed about 3 seconds after stage 1. The custom daemon requires the ordered pair within 10 seconds before requesting AP mode. |
| `FB 26 00 31` | in | CMD_FAC_SSID_POSTFIX 0x00 | Unknown, received on booting new version B013. |

The daemon deliberately does not implement or expose any channel-2 (PANEL2)
door unlock command. Only the main door relay (`FB 12 01 1E`) is supported.

## What The Stock Firmware Can Send

Recovered by [cmos486/wibox-media](https://github.com/cmos486/wibox-media) by
disassembling the stock `Sofia` binary. The transmit path is two functions,
`uart_write(buf, len)` with one caller and a frame builder with ten callers, so
this is the complete set the stock application can send. Names and line
numbers come from the binary's own error strings (`app/Functions/Uart.cpp`).

| Frame | Uart.cpp | Function |
|-------|----------|----------|
| `FB 10 00` | - | init / mode |
| `FB 10 xx` | - | init; `xx` is a device field, equal to the VDS address on one unit |
| `FB 12 01` | 698 | `UnlockChnLock` (open the door) |
| `FB 14 xx` | 535 | `OpenDoorBell` |
| `FB 14 00` | 546 | `CloseDoorBell` |
| `FB 15 00` | 619 | `CallGuard` |
| `FB 17 01` | 577 | `CallF1Func` |
| `FB 17 00` | 597 | `F1FuncOff` |
| `FB 19 xx` | 477 | `SetPushState` |
| `FB 25 xx` | 607 | `NoticeLedTest` |

The stock application announces its configured address at every start-up
(`CUart::Start`, then `FB 10 <addr>`); the MCU keeps whatever it already has.

Address programming (PB2) turns call divert off as a side effect: the MCU sends
`FB 19 00` in the same read as `FB 16 01`. The daemon turns divert back on when
`FB 16 00` ends programming mode. A user pressing the forward button never
comes paired with a mode change, so a deliberate "divert off" is kept.

Other unknown found:

```
CMD_FACTORY_MODE 0x%02x
AACB version 20190802 `FD 32 30 31 39 30 38 30 32 00`
```

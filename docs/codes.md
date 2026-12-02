# UART codes

Device is `/dev/ttySGK1`.
Direction `in` means read, `out` means write.

All codes start with hex `FB` and end with a CRC code. Sofia app outputs it as `uCrc` with two integer values.
`uCrc` output value is sum of all bytes, and sum of 11 (`xB`) and the data values.

Given code `FB 20 00`, CRC last value = `B + 20 + 00` = `0x2B`.
`uCrc = 326, 43`

In short: `crc = (0x0B + cmd + arg) & 0xFF`. The daemon's TX table in
`src/sip_media/intercom.c` is checked against this rule by `make test-intercom`.

| Code | Direction | Name | Description |
|------|-----------|------|-------------|
| `FB 00 00 FF` | in | unknown | Unknown, appeared after closing call. |
| `FB 10 00 1B` | out | unknown | Set after rebooting - CRecord::SetMode(2) |
| `FB 10 04 1F` | out | CUart::Start | Initialize the hardware? Run at Sofia start. |
| `FB 10 5E 79` | out | Unknown | Unknown. Appears after init. |
| `FB 11 00 1C` | in | AlarmReport | Calling at door from the outside. Additional params: ch = 1 |
| `FB 12 01 1E` | out | TRANSFER_CMD_UNLOCK_DOOR | Open the door, relay NO 1. |
| `FB 13 00 1E` | in | HANG_UP 0x00 | Received when door times out without response (30 seconds) |
| `FB 13 01 1F` | in | HANG_UP 0x01 | Received when opening door / StartStreamReader? |
| `FB 14 00 1F` | out | StopStreamReader | End intercom call. |
| `FB 14 01 20` | in/out | StartStreamReader | Start a door call. Received after call, success? Additional params. chn = 1, stream = 1 |
| `FB 14 11 30` | in/out | START_CALL_PANEL2 | Open intercom channel 2 ("PANEL2"), decoded from stock Sofia `CUart::OpenDoorBell(chn = 2)`. **Unverified on hardware**: it is not known whether it switches the video of an already open line or starts a new channel-2 call. Sent only by the opt-in secondary (hall) camera feature while the line is already open, and always followed by `FB 14 01 20` (revert) or `FB 14 00 1F` (stop). See `docs/sip_media.md`. |
| `FB 15 00 20` | out | CallGuard | Action to call guard. |
| `FB 15 03 23` | in | CallGuard_Error_2 | Guardian not available. |
| `FB 16 00 21` | in | MCU_STATE 0x00 | unknown, appears after init |
| `FB 16 01 22` | in | MCU_STATE 0x01 | After clicking button P2 (reset). LED blinks to red. |
| `FB 17 00 22` | out | F1FuncOff | Turn off optional F1 auxiliary relay/function. |
| `FB 17 01 23` | out | CallF1Func | Turn on optional F1 auxiliary relay/function. This is not the main door opener; Fermax uses F1/F2 for installation-specific extras such as an additional door, lights or lift relay. |
| `FB 18 04 27` | in | SAVE_ADDR 0x04 | Appears after configuring with button P2 and pressing the intercom button. |
| `FB 18 5E 81` | in | SAVE_ADDR 0x5e | Unknown. Appears after init. |
| `FB 19 00 24` | in/out | PUSH_STATE 0x00 | Physical call-forward state off, observed when the WiBox forward button is toggled. Also sent by Sofia `SetPushState(0)`. This is not a doorbell event. |
| `FB 19 01 25` | in/out | PUSH_STATE 0x01 | Physical call-forward state on. Also sent by Sofia `SetPushState(1)`. The daemon sends this once on boot when serial listening is enabled. This is not a doorbell event. |
| `FB 20 00 2B` | in | CMD_RESET | After clicking button P1 (wifi) 5 times. Triggers Sofia to delete wifi and reboot. |
| `FB 21 00 2C` | in | STA_TO_AP | Legacy direct station-to-AP request retained for compatible MCU revisions. |
| `FB 23 00 2E` | in | PHYSICAL_HANDSET_ANSWERED 0x00 | Pick the call from physical intercom phone. Additional params: ch = 1 |
| `FB 24 01 30` | in | CMD_DOWN_LONG 0x01 | Physical WiFi long-press stage 1, observed on GK7102S hardware. |
| `FB 24 02 31` | in | CMD_DOWN_LONG 0x02 | Long-press completion, observed about 3 seconds after stage 1. The custom daemon requires the ordered pair within 10 seconds before requesting AP mode. |
| `FB 26 00 31` | in | CMD_FAC_SSID_POSTFIX 0x00 | Unknown, received on booting new version B013. |

The daemon deliberately does not implement or expose any channel-2 (PANEL2)
door unlock command. Only the main door relay (`FB 12 01 1E`) is supported.

Other unknown found:

```
CMD_FACTORY_MODE 0x%02x
AACB version 20190802 `FD 32 30 31 39 30 38 30 32 00`
```

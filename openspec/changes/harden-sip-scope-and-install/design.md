# Design

## SIP scoping (observes network input, controls the door indirectly)

`on_rx_request`/`on_rx_response` first check the UDP source against
`sip_allowed_peers` (`sip_acl.c`, pure and unit-tested). Tokens: `auto`, `any`
or `*`, IPv4, IPv4/CIDR; loopback is always local. `auto` is evaluated on every
message so MQTT changes to `outgoing_call_target` apply immediately. Denied
requests get 403 (ACK is never answered), denied responses are consumed.
Logging is rate-limited.

`sip_calling_request_in_dialog()` matches Call-ID, the peer From tag against the
learned remote tag (skipped while unknown in an early outgoing dialog) and,
except for CANCEL, the To tag against our local tag. It is used for ACK, BYE,
CANCEL (481 on mismatch), INFO (481 unless the call is established) and
re-INVITE. A re-INVITE with our Call-ID but wrong tags gets 481 rather than
being treated as a new call. Asterisk re-INVITEs carry the dialog tags and keep
working for incoming and outgoing calls.

`sip_incoming_calls_enabled=0` answers new INVITEs with 603 and does not cancel
a pending outgoing call.

## RTP source filter

The audio RX thread accepts SIP RTP only when the source IP equals the SIP
target IP the daemon already sends to (the SIP signalling source). The port is
not enforced because NAT and some PBX setups send from a different port.

## Keyframe requests

The daemon binds `video_rtp_port + 1` (non-blocking) and drains it from the
main loop. RTCP from the active call peer containing PSFB PLI (FMT 1) or FIR
(FMT 4), and in-dialog SIP INFO bodies with `media_control` +
`picture_fast_update`, call `request_video_keyframe()`, which writes the
existing `FORCE_IDR` control at most every 500 ms.

## Install path

`scripts/pad_image.sh` appends `0xff` up to `ceil(size/64K)*64K + 64K`, capped at
the partition size (`0x00b10000`). cramfs ignores trailing data; erased NOR reads
`0xff`. `scripts/check_image_header.sh` runs without Docker and is called by
`verify_image.sh` with `--require-padding`.

## Updater

`flash_file()` calls `mlockall(MCL_CURRENT|MCL_FUTURE)` before unmounting and
erasing; failure aborts before flash is touched. `validate_cramfs_image()` checks
magic `0x28cd3d45`, the `Compressed ROMFS` signature and superblock size <= file
size for `--image` and downloaded images.

## Boot and supervision

`app_watchdog.sh` runs `"$APP_PATH; echo $? > RC_FILE"` under `script(1)` and
reads the status back; statuses 129..191 are logged as signals.
`run.sh` starts `telnetd` only when Dropbear fails/is missing or
`/mnt/mtd/telnet_enabled` exists. `reboot_schedule.sh` prints the cron line from
`/mnt/mtd/reboot_schedule` (empty/missing: default, `off`: none, invalid:
default plus warning).

No MQTT contract changes.

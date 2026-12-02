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

## Ring and building-line guards (observes UART/SIP, gates START_CALL)

`note_panel_ring()` (every ring) sets `ring_in_progress` and `last_ring_ms`.
Established calls clear `ring_in_progress`; handset answer, panel hang-up and
WiBox-initiated hang-ups (`note_local_hangup()`) also clear `last_ring_ms`.
The ring timeout clears `ring_in_progress`; if a SIP attempt is still running,
its later failure publishes `idle`. A non-established SIP termination keeps
`media_state=ringing` and records a non-terminal `sip_failed` while a ring is
pending.

Before a new (not in-dialog) INVITE reaches `sip_calling`, the guards answer
486: within `sip_incoming_block_after_hangup_ms` of a local hang-up, or with no
unconsumed ring in the last `sip_incoming_requires_ring_ms`. Both default to 0.

`hangup_on_door_unlock_delay_ms > 0` starts a detached thread that ends the call
only if the same Call-ID is still active after the delay.

The simulated DING calls `ensure_intercom_call_open()` only when
`developer_simulated_ding_opens_panel=1`.

## MQTT contract

New retained command/state pairs (discovery entities in parentheses):
`sip/allowed_peers` (text), `sip/incoming_enabled` (switch),
`sip/incoming_requires_ring_ms`, `sip/incoming_block_after_hangup_ms`,
`call/hangup_on_door_unlock_delay_ms` (numbers) and
`developer/simulated_ding_opens_panel` (config switch). Like existing settings,
Home Assistant publishes `.../set` retained; the broker replays it on every
reconnect, the daemon applies and republishes state. Invalid peer lists are
rejected and the current value is republished. `call/hangup_on_door_unlock/set`
is now subscribed (it was advertised but ignored). Discovery payloads stay
under the 2 KiB buffer; the SUBSCRIBE buffer grows to 4 KiB.

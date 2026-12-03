# Proposal

## Why

A review of v0.18.1 against a stock B013 install found code-level gaps:

- Any LAN host could send an out-of-dialog SIP INFO with `#` and reach
  `unlock_door("dtmf")`, auto-answer the door with an INVITE, or inject RTP
  into the panel speaker. The SIP endpoint had no peer scoping at all.
- `dd` of the release image to `/dev/mtdblock4` loses the last partial
  64 KiB block on some units (upstream #57); `verify_image.sh` had no size or
  cramfs checks although the spec claimed it.
- `app_watchdog.sh` logged tee's status, so aborts and segfaults appeared as
  "exited with code 0".
- Peers asking for a keyframe (RTCP PLI/FIR, SIP INFO `picture_fast_update`)
  were ignored.
- The updater erased `/usr` while its own code and libssl were paged from it,
  accepted any `--image` file and used a size limit below the partition size.
- The audio RX loop polled with `recvfrom(MSG_DONTWAIT)` + `usleep(1000)`.
- Root telnet ran on every boot until Dropbear started; the weekly reboot was
  hard-coded.

Real-device testing with outgoing SIP disabled and a talk-back server (Scrypted)
calling in also showed:

- `auto` silently followed `outgoing_call_target` even with outgoing calls off.
- A rejected outgoing SIP leg (404) ended `media_state=ringing` after ~60 ms.
- Any allowed host could answer the door at any time; answering sends
  START_CALL and occupies the shared building line, and HomeKit re-dialled
  23 ms after the WiBox's own BYE.
- The door-unlock hang-up was immediate, cutting the visitor's video.
- Developer simulated DING sent START_CALL on a real building.
- The HA "Hang Up on Door Unlock" switch did nothing: its command topic was
  never subscribed.

## What Changes

- SIP: `sip_allowed_peers` allow-list (default `auto` = host of
  `outgoing_call_target`), in-dialog matching (Call-ID + tags) for
  INFO/BYE/ACK/CANCEL/re-INVITE, out-of-dialog INFO answered 481 and ignored,
  `sip_incoming_calls_enabled` switch, incoming RTP accepted only from the
  negotiated remote address.
- Install: `pack` pads the image with `0xff` to a 64 KiB multiple plus one
  block; `scripts/check_image_header.sh` (called by `verify_image.sh`) enforces
  size, cramfs magic/signature, superblock size and padding.
- Supervisor logs the daemon's real exit status and signal.
- RTCP PLI/FIR on `video_rtp_port + 1` and SIP INFO `picture_fast_update`
  trigger the existing `FORCE_IDR` control (rate-limited). GOP defaults unchanged.
- Updater: `mlockall()` before erasing `mtd4`, cramfs validation for `--image`
  and downloads, `MAX_IMAGE_SIZE` = `0x00b10000`.
- Audio RX waits in `poll()` with a 20 ms timeout.
- `auto` applies only while outgoing SIP is enabled (warning otherwise);
  `sip_allowed_peers` and `sip_incoming_calls_enabled` become HA entities.
- A panel ring lasts until handset answer, panel hang-up, an established call
  or the ring timeout, independent of SIP leg results.
- `sip_incoming_requires_ring_ms` and `sip_incoming_block_after_hangup_ms`
  (default 0) guard the building line; HA numbers.
- `hangup_on_door_unlock_delay_ms` (default 0); HA number.
- `developer_simulated_ding_opens_panel` (default 0): simulated DING no longer
  sends START_CALL by default; HA switch.
- Subscribe `call/hangup_on_door_unlock/set`; the MQTT test checks every
  discovery command topic is subscribed. No setting is file-only.
- Boot telnet only as fallback (Dropbear missing/failed) or opt-in via
  `/mnt/mtd/telnet_enabled`; periodic reboot read from
  `/mnt/mtd/reboot_schedule` (default unchanged: Saturday 03:15).

## Non-goals

- H.264 `profile-level-id`/`sprop-parameter-sets` SDP work (separate branch);
  no `a=rtcp-fb` advertisement is added here for the same reason.
- Per-sink bitrate, Sofia warmup removal, base-image provenance.
- RTCP sender reports.

## Safety

- Defaults keep existing deployments working when the PBX is the
  `outgoing_call_target` host. Installations whose PBX/softphone differ must
  widen `sip_allowed_peers` (documented). A hostname target keeps the old
  accept-all behaviour with a warning.
- No new UART commands. Keyframe requests reuse the existing worker control.
- The updater refuses to erase if memory cannot be locked; flash is untouched
  in that case and the OTA guard is cleared.
- Hardware-facing behaviour (RTP filter, poll timing, RTCP, mlockall, padded
  image install, telnet fallback) needs device validation before release.

## Capabilities

### Modified Capabilities

- `sip-calling`, `access-control`, `audio-media`, `video-media`,
  `call-lifecycle`, `developer-controls`, `mqtt-home-assistant`,
  `installation-recovery`, `firmware-updates`, `runtime-resilience`,
  `network-services`, `boot-and-runtime`.

## Impact

Daemon (`sip_media.c`, `sip_calling.c`, new `sip_acl.c`, `keyframe_request.c`,
config), `firmware_update.c`, `Makefile` `pack`, image scripts, `run.sh`,
`app_watchdog.sh`, new `reboot_schedule.sh`, host tests and docs.

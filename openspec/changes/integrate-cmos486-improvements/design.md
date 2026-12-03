# Design: cmos486 integration

## Line ownership

| Path | Sends START_CALL? | Default |
|------|-------------------|---------|
| Backchannel (`trackID=2`) | Never | Offered to clients that request it |
| RTSP line hold | Yes, while viewers are connected | **Off** |
| VDS address read/write | No (sends `FB 10 xx` only) | Manual, armed |
| Audio health | No | Detect + one engine restart |

The backchannel playout thread asks a gate before every 20 ms frame. The gate
returns false while SIP RTP is active (SIP owns the AO) and, with
`rtsp_backchannel_requires_line=1`, while the intercom line is closed. The
gate reads a pthread-protected mirror of `call_active` because the playout
thread is not registered with PJLIB. Gated frames are discarded but paced, so
playback resumes in real time when the line opens.

Ring-guard semantics are unchanged: the backchannel never answers or places a
call. It is audible during calls that already passed `sip_allowed_peers`,
`sip_incoming_requires_ring_ms` and `sip_incoming_block_after_hangup_ms`.

## RTSP line hold

Imported from cmos486 8ee1a74 and default-off here, because a held line makes
the panel answer a doorbell press with a busy tone and the call never happens
(`docs/coexistence.md`), and deployments of this project keep RTSP open 24/7
(Scrypted). Disabling it from Home Assistant releases a line it holds.

## VDS address

`FB 10 xx` stores `xx` only while the MCU holds no address (reported as 250);
otherwise it acts as a status query. Hence:

- `VDS Address Read` sends `FB 10 04`, refused while the last report was 250
  (it would store 4). Nothing is sent automatically at boot.
- `VDS Address Write` requires `VDS Address Write Armed`, which is not
  retained, lapses after 120 s and disarms after one attempt. Retained
  write/arm/read commands are ignored.
- `CMD_RESET` (sent after 5x PB2, which clears the address) still reboots,
  except while armed, so the address can be written before the Sofia warm-up
  writes its own back.

## Audio health

The capture thread tracks the peak distance from A-law zero. The main loop
evaluates it every 5 s while RTSP audio listeners exist. 20 s flat: Health =
PROBLEM, one engine restart (`audio_silence_recovery_enabled`). Reboot after
three faults only with `audio_silence_reboot_enabled=1` and never during a SIP
call or with the line open.

## Factory mode (skipped)

cmos486 d524cf2 execs the stock `run-orig.sh` when `/mnt/mtd/factory` exists.
Rejected: in stock mode the Fermax application, its cloud and its updater own
the device, the way back depends on SSH/serial surviving that, and a stock
update could overwrite `mtd4`. Its purpose (pairing) is now covered by the
armed VDS write.

## Settings plumbing

`mqtt.c` holds one table (key, topic, name, switch/number, range). It drives
discovery, the SUBSCRIBE list, `/set` parsing and the republish on connect;
the daemon applies values through one callback keyed by config key.

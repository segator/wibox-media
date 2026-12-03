# Proposal: Integrate selected cmos486/wibox-media improvements

## Intent

[cmos486/wibox-media](https://github.com/cmos486/wibox-media) (branch
`custom`, GPL-3.0 like upstream) carries go2rtc two-way audio, RTSP interop
fixes, a deep-review batch of correctness fixes, VDS address handling and an
audio-capture health check. Bring the parts that fit this project without
changing its core rule: **the building line is never opened without a ring or
call unless the user explicitly opts in.**

## Scope

- ONVIF audio backchannel: sendonly PCMA `trackID=2`, RTP extension/padding
  parsing, reframing to the AO frame size, a 200 ms jitter buffer drained on
  an 8 kHz clock. Gated: client audio plays only while the line is already
  open (or with `rtsp_backchannel_requires_line=0`); a SIP call's audio owns
  the speaker.
- RTSP interop: `461` for UDP-only SETUP, video-worker reconcile loop,
  bounded client I/O, race-free client slots.
- Deep-review fixes: bounded config copies, UART parser bounds, BYE target
  lifetime, SDP port range, watchdog bounds, serialized video-worker start,
  MQTT socket teardown under the I/O lock, recursive mutex for
  `current_session`, zeroed AO frame, locked control-fd writes, PJLIB thread
  registration for MQTT callbacks.
- Monotonic-clock scheduling of main-loop periodic work; DHCP local-IP
  refresh for SIP (non-blocking).
- Optional RTSP line hold (`rtsp_intercom_line_enabled`, **default 0**) with
  backoff and a latched `rtsp_intercom_line_max_seconds` cap.
- VDS address: decode `SAVE_ADDR`, read on demand, write behind an arm switch.
- Audio capture silence detection, Health entities, engine restart; reboot
  opt-in.
- Every new setting is a Home Assistant entity (retained, subscribed).
- Docs: `vds-bus.md`, `coexistence.md`, `codes.md` additions, with
  attribution.

## Non-goals

- cmos486's OTA/release scripts, build instructions and private-path tooling.
- The scheduled-reboot/timezone/NTP maintenance change (this project already has
  `/mnt/mtd/reboot_schedule`); possible follow-up.
- Factory-mode boot of the stock firmware (see design.md).
- Any default that opens the building line without a ring or call.

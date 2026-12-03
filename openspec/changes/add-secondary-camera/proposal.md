# Proposal: Secondary (hall) camera switch

## Intent

Let an automation briefly show the building's second camera (for example a
hall camera behind a video switcher on the F1 auxiliary output) in the existing WiBox video stream
while a call is already open, then return to the entrance panel. The target
flow is: door unlocked during a call, call kept about 5 s, hall camera shown
about 5 s, then the Scrypted plugin hangs up.

## Scope

- Show the hall camera with F1 ON (`FB 17 01 23`) and return with F1 OFF
  (`FB 17 00 22`). Recognise the channel-2 frame `FB 14 11 30` on RX for
  observability only; it is never sent (verified: it ends an open call).
- Add `video_secondary_enabled` (default 0) and `video_secondary_max_ms`
  (default 5000, clamped 1000..15000), controllable from Home Assistant as a
  switch and a number, persisted through retained MQTT commands.
- Subscribe `call/hangup_on_door_unlock/set`, whose switch was already
  discovered but never subscribed.
- Add the MQTT command `camera/secondary/set` (`ON`/`PRESS`/duration in ms),
  the retained state `camera/secondary` plus `camera/secondary/reason`, and a
  `Show Hall Camera` Home Assistant button only when enabled.
- Switch only while the panel line is already open, send F1 OFF after the
  duration, send F1 OFF and cancel the revert when the line closes first or the
  daemon shuts down, and force an IDR on both switches.
- Prometheus counters for switches and refusals.
- Host tests and a documented one-time device validation procedure.

## Non-goals

- No channel-2 door unlock (`FB 12 02 1F` is not implemented or exposed).
- No second RTSP path or parallel stream: the WiBox has one video input.
- No handling of channel-2 rings or handset answers.
- No opening of the panel line by this feature.
- No build, deploy or flashing as part of this change.

## Safety

Hardware findings (reference installation): channel 2 (`FB 14 11 30`) sent
while channel 1 is open makes the MCU reply `FB 13 01 1F` (HANG_UP_1) and the
call ends; sent while idle it is echoed but shows no camera. Holding F1 on
during an open call shows the hall camera; F1 off returns to the street panel.
The feature is therefore F1-based, off by default (F1 wiring is
installation-specific), refuses to act unless the line is already open, is
limited to at most 15 s, allows only one switch at a time, never touches the
main call, and always sends F1 OFF (timer, line close, disable or shutdown) so
the relay is never left on.

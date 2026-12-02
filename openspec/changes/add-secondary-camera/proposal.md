# Proposal: Secondary (hall) camera switch

## Intent

Let an automation briefly show the building's second camera (for example a
hall camera on intercom channel 2, "PANEL2") in the existing WiBox video stream
while a call is already open, then return to the entrance panel. The target
flow is: door unlocked during a call, call kept about 5 s, hall camera shown
about 5 s, then the Scrypted plugin hangs up.

## Scope

- Add the TX command `START_CALL_PANEL2` (`FB 14 11 30`), decoded from stock
  Sofia `CUart::OpenDoorBell(2)`, and recognise the same frame on RX for
  observability only.
- Add `video_secondary_enabled` (default 0) and `video_secondary_max_ms`
  (default 5000, clamped 1000..15000), controllable from Home Assistant as a
  switch and a number, persisted through retained MQTT commands.
- Subscribe `call/hangup_on_door_unlock/set`, whose switch was already
  discovered but never subscribed.
- Add the MQTT command `camera/secondary/set` (`ON`/`PRESS`/duration in ms),
  the retained state `camera/secondary` plus `camera/secondary/reason`, and a
  `Show Hall Camera` Home Assistant button only when enabled.
- Switch only while the panel line is already open, revert to `START_CALL`
  after the duration, cancel the revert when the line closes first, and force
  an IDR on both switches.
- Prometheus counters for switches and refusals.
- Host tests and a documented one-time device validation procedure.

## Non-goals

- No channel-2 door unlock (`FB 12 02 1F` is not implemented or exposed).
- No second RTSP path or parallel stream: the WiBox has one video input.
- No handling of channel-2 rings or handset answers.
- No opening of the panel line by this feature.
- No build, deploy or flashing as part of this change.

## Safety

`FB 14 11 30` is unverified on hardware: mid-call it may switch the video
source or start a new channel-2 call on the shared building line. The feature
is therefore off by default, refuses to act unless the line is already open,
is limited to at most 15 s, allows only one switch at a time, and always
restores the main panel (`START_CALL`) or relies on the normal `STOP_CALL` at
hang-up, never sending `START_CALL` after `STOP_CALL`. A single short device
test (see `docs/sip_media.md`) validates or rejects the semantics.

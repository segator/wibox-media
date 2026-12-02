# Proposal: Street camera on demand

## Intent

Let Home Assistant or HomeKit (through Scrypted) look at the street panel
camera without a ring, the same as pressing the indoor monitor's auto
switch-on button, for a short, bounded time.

## Scope

- MQTT command `camera/main/set` (`ON`/`PRESS` to show, `OFF` to stop early),
  never acted on when retained; retained state `camera/main/state`
  (`ON`/`OFF`) and `camera/main/reason`; Home Assistant button
  `Show Street Camera`.
- Settings `monitor_enabled` (default 0) and `monitor_max_seconds` (default
  20, clamped 5..60) in `sip_media.conf`, exposed as the config entities
  `Street Camera On Demand Enabled` and `Street Camera On Demand Duration`
  (retained `/set` commands, like the other settings).
- Open the idle line with `START_CALL` and close it with `STOP_CALL` after the
  hold; refuse while disabled, while the line is already in use, while a ring
  is in progress or while a SIP call exists.
- Release early on a ring (`STOP_CALL` at once, so the ring proceeds), on any
  line close, on `OFF`, when disabled and at shutdown; hand the line over to an
  answered SIP call without `STOP_CALL`.
- Prometheus counters for requests and refusals.

## Non-goals

- No automatic or periodic opening (RTSP viewers already have their own,
  separate opt-in line hold).
- No extension of an active hold: a second request is refused.

## Safety

The VDS bus is shared with the whole building: while it is held other indoor
monitors cannot use it and a visitor may get a busy tone. The feature is off by
default, bounded to 60 s, refused when anything else uses the line, and gives
the bus back as soon as a ring arrives.

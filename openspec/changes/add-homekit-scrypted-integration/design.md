# Design: HomeKit via Scrypted integration

## Components

| Component | Observes or controls | Notes |
|---|---|---|
| Scrypted RTSP Camera | Observes | Reads `rtsp://<wibox>:8554/live`; never sends `START_CALL` |
| MQTT ring sensor script | Observes | Subscribes to `media/state` (retained); turns on 2 s after `ringing`, holds 30 s |
| MQTT door lock script | Controls | Publishes non-retained `door/open/set = PRESS`; follows `door/unlocked` |
| WiBox Intercom plugin | Controls | Places an incoming SIP call to the WiBox, which opens the panel line |

The daemon architecture is unchanged. The plugin is a Scrypted `MixinProvider`
that adds `Intercom` to an existing camera, so the camera and its HomeKit
pairing stay as they are.

## MQTT

No new topics. The scripts use existing contracts:

- `media/state` is retained by the WiBox. On (re)connect the sensor receives the
  retained value; only `ringing` starts the timer, so a reconnect during `idle`
  causes no ring.
- `door/open/set` is published non-retained. The daemon ignores retained button
  commands, so a broker reconnect cannot replay an unlock.

## Line safety in the plugin

- Ring guard: `startIntercom` is refused unless the camera reported
  `binaryState = true` within the ring window (default 90 s, on by default).
- Ring consumption: a remote BYE from the WiBox, or a configured lock reporting
  `Unlocked` during a session, consumes the ring. HomeKit restarts talk-back
  immediately after a remote BYE (measured 23 ms), so without this the line
  would re-open right after the door was opened.
- No-redial window: for 10 s after the WiBox ended the call, or after the
  plugin's own door-unlock hang-up, every start is refused even with the ring
  guard off.
- Door-unlock hang-up: with a lock configured, the plugin hangs up after a delay
  (default 5 s). The WiBox `hangup_on_door_unlock` switch must then be OFF.

## Packaging

The plugin lives in `integrations/scrypted-wibox/` with its own `package.json`,
lock file and `npm test` (Node test runner with a fake WiBox UA). It is not part
of the firmware build, and build outputs (`node_modules`, `dist`, `out`,
`.test-out`) are ignored.

# Design: Secondary (hall) camera switch

## Component role

`wibox-media-daemon` **controls hardware** here: it writes F1 ON
(`FB 17 01 23`) and F1 OFF (`FB 17 00 22`) to `/dev/ttySGK1`. It never sends
channel 2 (`FB 14 11 30`); the RX table only logs that frame and never changes
line state from it.

## Flow

1. MQTT `camera/secondary/set` arrives on the MQTT thread. Retained messages
   are ignored. `ON`/`PRESS`/`1` select the configured maximum; a positive
   integer is a duration in ms; anything else is ignored.
2. `request_secondary_camera()` refuses with a reason when the feature is
   disabled, the line is not open (`call_active` false), a switch is already
   active, or the UART write fails. Refusals are logged, published as
   `camera/secondary` + `camera/secondary/reason = refused:<reason>` and
   counted.
3. Otherwise, under `intercom_command_mutex` (the same mutex that serialises
   `START_CALL`/`STOP_CALL`) it sends F1 ON, marks the switch
   active with a new generation, publishes `ON`, forces an IDR and starts a
   detached revert thread.
4. The revert thread sleeps in 50 ms steps and exits early if the generation
   changes. At the deadline it takes `intercom_command_mutex` then
   `secondary_camera_mutex`, re-checks the generation, and only then sends
   F1 OFF (`FB 17 00 22`), publishes `OFF/reverted` and forces an IDR. The main
   call is never touched (no `START_CALL`/`STOP_CALL`).
5. `clear_intercom_call_state()` (every SIP/UART/handset/snapshot close path)
   and daemon shutdown call `secondary_camera_cancel()`, which bumps the
   generation and, if the switch was active, sends F1 OFF and publishes
   `OFF/line_closed`. Exactly one of revert/cancel claims an active switch, so
   F1 OFF is sent once.
6. The `F1 Function` button sends a 500 ms ON/OFF pulse; while the hall camera
   is active it skips its OFF so the hall camera keeps its duration.

Lock order is `intercom_command_mutex` → `secondary_camera_mutex`; the UART
hang-up path takes only `secondary_camera_mutex`.

## MQTT retention and reconnect

- `camera/secondary/set` is subscribed but retained messages are ignored.
- `camera/secondary` and `camera/secondary/reason` are retained. On every
  (re)connect the daemon republishes the last known state and reason
  (`OFF`/`idle` after start).
- `camera/secondary/enabled/set` and `camera/secondary/max_ms/set` are
  configuration topics: retained messages are accepted and replayed on
  reconnect, and the clamped value is republished as retained state
  (`camera/secondary/enabled`, `camera/secondary/max_ms`). Disabling while the
  switch is active reverts immediately; toggling republishes or clears the
  button discovery. The host MQTT test asserts every discovered command topic
  is subscribed.
- The `Show Hall Camera` button discovery is retained when enabled and cleared
  (empty retained payload) when disabled.

## Architecture

No new threads beyond a short-lived detached revert thread per switch, the same
pattern as the ringing timeout. No change to the video worker: the source switch
happens on the building line and the worker keeps encoding the single input.

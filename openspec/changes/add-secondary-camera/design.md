# Design: Secondary (hall) camera switch

## Component role

`wibox-media-daemon` **controls hardware** here: it writes `FB 14 11 30` and
`FB 14 01 20` to `/dev/ttySGK1`. The RX table only observes a possible
`FB 14 11 30` acknowledgement and never changes line state from it.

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
   `START_CALL`/`STOP_CALL`) it sends `START_CALL_PANEL2`, marks the switch
   active with a new generation, publishes `ON`, forces an IDR and starts a
   detached revert thread.
4. The revert thread sleeps in 50 ms steps and exits early if the generation
   changes. At the deadline it takes `intercom_command_mutex` then
   `secondary_camera_mutex`, re-checks the generation and `call_active`, and
   only then sends `START_CALL` (`FB 14 01 20`), publishes `OFF/reverted` and
   forces an IDR.
5. `clear_intercom_call_state()` (every SIP/UART/handset/snapshot close path)
   cancels the switch by bumping the generation and publishes
   `OFF/line_closed`. `close_intercom_call()` holds `intercom_command_mutex`
   while sending `STOP_CALL` and clearing state, so a revert can never send
   `START_CALL` after `STOP_CALL`.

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

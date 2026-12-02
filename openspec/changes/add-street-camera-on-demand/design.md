# Design: Street camera on demand

## Component role

`wibox-media-daemon` **controls hardware**: it writes `FB 14 01 20`
(`START_CALL`) and `FB 14 00 1F` (`STOP_CALL`) to `/dev/ttySGK1` through the
existing `ensure_intercom_call_open()` / `close_intercom_call()` helpers, so
the line state (`call_active`), the reopen guard and MQTT/Prometheus line state
stay consistent with every other line owner.

## State

`monitor_mutex` guards `monitor_active` and a generation counter. Exactly one
caller ends a hold (`monitor_take()`); that caller decides whether to send
`STOP_CALL`. `monitor_mutex` is never held while calling the intercom helpers,
so the lock order with `intercom_command_mutex` cannot invert.

## Flow

1. `camera/main/set` (non-retained) reaches `request_main_camera()`.
2. Refusals: `disabled`, `already_active`, `busy` (line active, ring in
   progress or SIP call present), `uart_error`. Each is logged, published as
   `camera/main/reason = refused:<reason>` and counted.
3. The hold is claimed before `START_CALL` so a ring or hang-up that arrives
   while the command goes out ends it; if it was ended meanwhile, the line is
   released again unless a SIP call owns it.
4. A detached timer thread polls the generation every 50 ms and, at the
   deadline, sends `STOP_CALL` (unless a SIP call owns the line) and publishes
   `OFF/timeout`.
5. Early ends:
   - `ALARM_REPORT`: `STOP_CALL` before the ring is handled (`ring`).
   - `clear_intercom_call_state()` (UART hang-up, door-open clear, any close):
     no command, `line_closed`.
   - SIP call established on the held line: no command, `handover`; the call
     closes the line when it ends.
   - `OFF`, `monitor_enabled` turned off, shutdown: `STOP_CALL`.
6. The hall camera (F1) only needs an open line, so it works during a hold.

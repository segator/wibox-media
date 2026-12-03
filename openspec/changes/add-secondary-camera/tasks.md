# Tasks

- [x] Recognise `START_CALL_PANEL2` (`FB 14 11 30`) on RX for logging only
      (`make test-uart-protocol`); it is not a TX command.
- [x] Add `video_secondary_enabled` / `video_secondary_max_ms` with clamping
      (`make test-config`, `make test-runtime-config`).
- [x] Add the MQTT command, retained state/reason and conditional HA button
      (`make test-mqtt`).
- [x] Guarded switch, timed revert and cancellation on line close; refusal when
      disabled, idle, busy or on UART error (`make test-sip-media-orchestration`).
- [x] HA switch/number for both settings, subscribed and applied; every
      discovered command topic asserted as subscribed (`make test-mqtt`).
- [x] Prometheus switch/refusal counters (`make test-prometheus`).
- [x] Document configuration, MQTT contract, risks and the validation test in
      `docs/sip_media.md` and `docs/codes.md`.
- [x] Hardware investigation: channel 2 (`FB 14 11 30`) ends an open call
      (`FB 13 01 1F`); F1 ON/OFF during a call switches to the hall camera and
      back.
- [x] Switch with F1 ON/OFF instead of channel 2; F1 OFF on line close and
      shutdown; F1 button pulse does not cut an active switch
      (`make test-sip-media-orchestration`).
- [ ] Hardware validation of the F1-based build: during an established call
      publish `camera/secondary/set = PRESS` once and confirm the RTSP image
      shows the hall camera for at most 5 s and returns, call still open.
- [ ] Build and deploy (separate, explicitly approved task).

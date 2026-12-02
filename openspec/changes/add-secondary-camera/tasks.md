# Tasks

- [x] Add `START_CALL_PANEL2` to the intercom TX table and the RX table, with
      checksum assertions (`make test-intercom`, `make test-uart-protocol`).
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
- [ ] Hardware validation (explicitly approved, one run, quiet time): during an
      established call publish `camera/secondary/set = PRESS` once and confirm
      the RTSP image changes for at most 5 s and returns. If not, disable the
      feature.
- [ ] Build and deploy (separate, explicitly approved task).

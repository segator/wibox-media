# Tasks

- [x] `monitor_enabled` / `monitor_max_seconds` with clamping
      (`make test-config`).
- [x] MQTT command, retained state/reason, HA button and config entities
      (`make test-mqtt`).
- [x] Hold, timeout, refusals, ring release, line-close end, SIP hand-over and
      F1 during a hold (`make test-sip-media-orchestration`).
- [x] Prometheus counters (`make test-prometheus`).
- [x] Document behaviour, shared-bus trade-off and the Scrypted switch
      (`docs/sip_media.md`, `docs/codes.md`, `docs/homekit_scrypted.md`).
- [ ] Device validation: press `Show Street Camera`, see the street image for
      the hold time, ring during a hold and confirm the ring is not lost.

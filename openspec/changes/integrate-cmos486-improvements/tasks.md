# Tasks

- [x] Cherry-pick the deep-review, RTSP interop, backchannel, jitter-buffer,
      DHCP refresh and monotonic scheduling commits, with attribution.
- [x] Make the DHCP refresh non-blocking on the ring path
      (`make test-sip-media-orchestration`).
- [x] Default `rtsp_intercom_line_enabled=0`; HA switch and max-hold number;
      disabling releases the line (`make test-sip-media-orchestration`).
- [x] Backchannel enable switch and line gate; 461, RTP X/P parsing and
      reframing (`make test-rtsp`, `make test-sip-media-orchestration`).
- [x] VDS address sensor/read/arm/write with retained-command rejection
      (`make test-mqtt`, `make test-sip-media-orchestration`).
- [x] Audio silence health with opt-in reboot (`make test-sip-media-orchestration`).
- [x] Config keys and defaults (`make test-config`).
- [x] Docs: README, `sip_media.md`, `homekit_scrypted.md`, `codes.md`,
      `vds-bus.md`, `coexistence.md`.
- [ ] Device validation (see PR checklist): backchannel through go2rtc during
      a call, gate closed while idle, VDS read, armed write on a spare/cleared
      MCU, health stays OK on an idle bus with Scrypted connected.

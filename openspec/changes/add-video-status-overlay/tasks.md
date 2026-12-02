# Tasks

## 1. Specify

- [x] 1.1 Overlay states, configuration, Home Assistant entities and failure
      behaviour.

## 2. Implement

- [x] 2.1 `video_osd.c`: state machine, UTF-8, rendering, shared page, driver.
- [x] 2.2 Font generator (`scripts/gen_osd_font.py`) and committed font header.
- [x] 2.3 GADI OSD backend in the video worker (plane 0 / area 0).
- [x] 2.4 Line-state hook in `set_call_active_status()`, hall-camera source hook.
- [x] 2.5 Configuration keys, MQTT switch/number/text entities (`config`).

## 3. Tests

- [x] 3.1 `tests/video_osd_test.c`: state machine, UTF-8 (incl. a Portuguese
      sample), truncation, Home Assistant text validation, unknown glyphs,
      rendering, driver with a stub backend,
      failure latch.
- [x] 3.2 Orchestration: UART, street camera and hall camera reach the overlay;
      MQTT text callbacks.
- [x] 3.3 Config parser and MQTT discovery/category checks.

## 4. Verify and Deploy

- [ ] 4.1 Build firmware image in CI.
- [ ] 4.2 On a WiBox: enable the overlay, check the idle band over RTSP, the
      connecting band after `START_CALL`, a clean picture afterwards, and that
      `/tmp/wibox-video-worker.log` shows no `[OSD] ... failed`.

# Tasks

## 1. Implement

- [x] 1.1 `mqtt.c`: discovery groups (`device_json` + `via_device`).
- [x] 1.2 `config.c`: `config_validate_github_repo()`, `config_set_value()`.
- [x] 1.3 `mqtt.c`/`sip_media.c`: `firmware/update/repo` text, save, refresh.
- [x] 1.4 `sip_media.c`: start-up F1 OFF, street-camera line marker and release.
- [x] 1.5 `mqtt.c`: camera reasons start as `startup`.
- [x] 1.6 `sip_media.c`: no OSD source-change hook on hall camera switches.
- [x] 1.7 `firmware_update --repo-exists`; the daemon rejects unknown or
      unverifiable repositories before saving (worker thread, 10 s bound).

## 2. Tests

- [x] 2.1 `tests/mqtt_native_mock.py`: device groups, repo text, startup states.
- [x] 2.2 `tests/config_coverage_test.c`: repo validator, config write-back.
- [x] 2.3 `tests/sip_media_orchestration_test.c`: marker lifecycle, start-up
      recovery, repo check/save, hall camera switch keeps the overlay off.
- [x] 2.4 `tests/firmware_update_mock_test.c`: `--repo-exists` 200/404/error.

## 3. Docs

- [x] 3.1 `docs/getting_started.md`, `docs/sip_media.md`.

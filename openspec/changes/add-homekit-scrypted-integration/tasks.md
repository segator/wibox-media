# Tasks

- [x] Write `docs/homekit_scrypted.md` from the tested setup and measurements.
- [x] Add the plugin source, tests and lock file under `integrations/scrypted-wibox/`
      with a neutral package name and a `.gitignore`.
- [x] Map ring-guard scenarios to `npm test` in `integrations/scrypted-wibox`
      (`RingGuard refuses without a recent ring and allows within the window`,
      `RingGuard.consume requires a new ring after the WiBox hung up`,
      `remote BYE ends the call and is answered 200 OK`).
- [x] Link the guide from `README.md`, `docs/getting_started.md`,
      `docs/sip_media.md` and `AGENTS.md`.
- [x] Hardware validation (2026-12-02, v0.18.1): real ring → HomeKit notification,
      live video, two-way audio and door open; live view alone sends no `START_CALL`;
      plugin refuses the HomeKit redial after a WiBox hang-up.
- [ ] Hardware validation: door-unlock hang-up after the configured delay with
      `hangup_on_door_unlock` OFF.
- [ ] Hardware validation: HomeKit Secure Video clip recorded on a real ring.
- [ ] On archive: add `homekit-integration` to `openspec/coverage.txt`,
      `docs/specifications.md` and the capability count in
      `scripts/verify_openspec_coverage.sh`; add `test-evidence.tsv` and
      `test-coverage.tsv` rows for the plugin tests.

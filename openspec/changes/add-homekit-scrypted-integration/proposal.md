# Proposal: HomeKit via Scrypted integration

## Why

The only documented client route is an outgoing SIP call to Asterisk or another
SIP client, usually through Home Assistant SIP Core. Remote use then needs a VPN
or STUN/TURN, phones are managed in Asterisk config files, and ringing on iOS
needs the app in the foreground.

The firmware already exposes what an Apple Home doorbell needs: RTSP video and
audio, MQTT ring state and door commands, and an auto-answering incoming SIP
endpoint. A tested Scrypted setup turns these into a HomeKit doorbell with
lock-screen notifications, live view, two-way audio and a door lock, with remote
access through an Apple home hub.

## What Changes

- Add `docs/homekit_scrypted.md`: architecture, comparison with the SIP route,
  requirements, network rules, step-by-step setup with the Scrypted scripts,
  behaviour and limitations, troubleshooting and security notes.
- Add the Scrypted talk-back plugin source under `integrations/scrypted-wibox/`
  (package `@wibox-media/scrypted-wibox-intercom`) with its host tests.
- Link the guide from `README.md`, `docs/getting_started.md`, `docs/sip_media.md`
  and `AGENTS.md`.
- Add the `homekit-integration` capability describing the plugin's line-safety
  behaviour (ring guard, ring consumption, door-unlock hang-up).

## Non-goals

- No firmware, daemon, MQTT contract or configuration change.
- The plugin is not packaged in the firmware image or the release workflow.
- No hall-camera (PANEL2) selection; it stays an experimental pointer.
- The SIP route stays supported and unchanged.

## Safety

- Answering an incoming SIP call sends `START_CALL` and occupies the shared
  building line. The plugin calls the WiBox only within a ring window after a
  doorbell ring, and never redials within 10 s after the WiBox hung up.
- The guide forbids the simulated `DING` for routine tests because it opens the
  panel line; it documents an MQTT publish of `media/state` instead.
- The guide requires firewall restriction of unauthenticated SIP/RTP to the
  Scrypted host and RTSP Basic auth.

## Impact

- New files: `docs/homekit_scrypted.md`, `integrations/scrypted-wibox/**`.
- Updated docs: `README.md`, `docs/getting_started.md`, `docs/sip_media.md`,
  `AGENTS.md`.

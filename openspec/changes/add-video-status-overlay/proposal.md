# Proposal: Video Status Overlay

## Intent

While the intercom line is closed, and for 1-3 s after `START_CALL`
(`FB 14 01 20`) until the panel camera's signal arrives, the SoC encodes a plain
blue picture. SIP, RTSP and HomeKit (Scrypted) viewers cannot tell it from a
broken camera. Burn a small status band into the H.264 main stream with the
encoder's hardware OSD so viewers know what is happening.

## Scope

- `video_osd_status_enabled` (default off), `video_osd_connecting_ms` (default
  3000, 0-15000), `video_osd_text_idle` (default `No call`) and
  `video_osd_text_connecting` (default `Connecting camera…`) in
  `sip_media.conf`, exposed as Home Assistant switch, number and text entities
  with `entity_category: config`.
- Line closed: idle text. Line opened by any owner: connecting text for
  `video_osd_connecting_ms`, then no band. A hall camera switch while open is
  not a line open: no connecting text.
- Texts are UTF-8 (max 32 characters), rendered at runtime with a committed
  public-domain 8x8 bitmap font (ASCII, Latin-1, `…`; others as `?`).
- One generic notify hook (`video_osd_notify_line`) in the line-state setter,
  so every line owner (UART, SIP, RTSP line hold, street camera on demand) is
  covered.

## Non-goals

- No runtime font engine, no font files on the device.
- No overlay on the JPEG snapshot stream.
- No signal-present detection: the SDK exposes no such indicator, so the
  connecting state uses a fixed timer.

## Safety

- Off by default; with it off the OSD hardware is never touched.
- The UART/SIP paths only store values in a shared page; the OSD calls run in
  the video worker's capture loop.
- Any `gadi_osd_*` failure is logged once and disables the overlay for the
  daemon run; video and calls are unaffected.

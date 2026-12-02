# Proposal: Configurable H.264 SDP Profile

## Intent

Let the advertised H.264 `profile-level-id` match what the D1 encoder really
emits, so WebRTC peers reached through Asterisk (SIP Core in Home Assistant)
can negotiate and decode WiBox video.

## Evidence

A 12 s RTSP capture from a v0.18.1 WiBox (SPS parsed with ffmpeg
`trace_headers`) shows `profile_idc=77` (Main), `constraint_set1_flag=1`,
`level_idc=30`, `frame_mbs_only_flag=1`, CABAC, no B-frames: the real
`profile-level-id` is `4d401e`. SIP and RTSP SDP currently hard-code
`42e01e` (Constrained Baseline).

## Scope

- New key `video_h264_profile_level_id` (six hex digits, default `42e01e`,
  invalid values ignored).
- SIP offer SDP and RTSP DESCRIBE SDP use the configured value.
- Host tests for SDP output, validation and config parsing.

## Non-goals

- No change to the encoder, resolution, bitrate or packetization.
- Default stays `42e01e` so existing SIP/RTSP clients see no change.
- No MQTT/Home Assistant entity for the key.

## Safety

SDP text only. Audio negotiation and `video_enabled` gating are unchanged.

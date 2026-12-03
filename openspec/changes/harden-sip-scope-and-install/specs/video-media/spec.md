# Video-media delta

## ADDED Requirements

### Requirement: Keyframe on peer request

The daemon SHALL request an IDR from the running video worker when the SIP
video peer sends RTCP PLI or FIR to `video_rtp_port + 1`, or an in-dialog SIP
INFO `picture_fast_update` media-control body. Requests SHALL be rate-limited
and SHALL NOT change the configured GOP.

#### Scenario: Peer reports picture loss

- GIVEN SIP video is attached to the worker
- WHEN the call peer sends RTCP PLI
- THEN the worker receives `FORCE_IDR`
- AND further requests within the rate limit are ignored

# Video-media delta

## ADDED Requirements

### Requirement: Secondary camera switch on an open line

When `video_secondary_enabled` is ON and the panel line is already open, the
daemon SHALL send `FB 14 11 30` to show the secondary camera on the single video
input, SHALL send `FB 14 01 20` after at most `video_secondary_max_ms`
(1000..15000 ms) while the line is still open, and SHALL request an IDR frame on
each switch. The daemon SHALL NOT open the panel line for this feature and
SHALL NOT send `FB 14 01 20` after the line has been closed.

#### Scenario: Feature disabled

- GIVEN `video_secondary_enabled=0`
- WHEN a secondary camera request arrives
- THEN no UART frame is sent
- AND the request is reported as refused with reason `disabled`

#### Scenario: Line not open

- GIVEN the feature is enabled and no panel line is open
- WHEN a secondary camera request arrives
- THEN no UART frame is sent and the line stays closed
- AND the request is reported as refused with reason `line_not_open`

#### Scenario: Switch and revert during a call

- GIVEN the feature is enabled and a call holds the panel line open
- WHEN a secondary camera request arrives
- THEN the daemon sends `FB 14 11 30` and reports the camera as active
- AND after the effective duration sends `FB 14 01 20` and reports `reverted`

#### Scenario: Call ends before the revert

- GIVEN the secondary camera is active
- WHEN the call ends and the daemon sends `FB 14 00 1F`
- THEN the pending revert is cancelled
- AND no `FB 14 01 20` is sent afterwards

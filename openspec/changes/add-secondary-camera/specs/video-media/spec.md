# Video-media delta

## ADDED Requirements

### Requirement: Secondary camera switch on an open line

When `video_secondary_enabled` is ON and the panel line is already open, the
daemon SHALL send F1 ON (`FB 17 01 23`) to show the secondary (hall) camera on
the single video input, SHALL send F1 OFF (`FB 17 00 22`) after at most
`video_secondary_max_ms` (1000..15000 ms), and SHALL request an IDR frame on
each switch. The daemon SHALL NOT open, re-open or close the panel line for
this feature (no `FB 14 01 20` or `FB 14 00 1F`), SHALL NOT send channel 2
(`FB 14 11 30`), and SHALL send F1 OFF whenever the line closes or the daemon
shuts down while the switch is active.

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
- THEN the daemon sends `FB 17 01 23` and reports the camera as active
- AND after the effective duration sends `FB 17 00 22` and reports `reverted`
- AND the main call is left open with no `FB 14 01 20` or `FB 14 00 1F` sent

#### Scenario: Call ends before the revert

- GIVEN the secondary camera is active
- WHEN the call ends and the daemon sends `FB 14 00 1F`
- THEN the daemon sends `FB 17 00 22` once
- AND the pending revert is cancelled and sends nothing afterwards

#### Scenario: F1 button during the hall camera

- GIVEN the secondary camera is active
- WHEN the F1 Function button is pressed
- THEN F1 is not switched off by the button pulse
- AND the secondary camera revert sends the final `FB 17 00 22`

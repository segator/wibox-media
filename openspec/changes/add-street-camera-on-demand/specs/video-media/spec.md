# Video-media delta

## ADDED Requirements

### Requirement: Street camera on demand

When `monitor_enabled` is ON and the line is idle (no open line, no ring in
progress, no SIP call), a street camera request SHALL send `FB 14 01 20` and
SHALL send `FB 14 00 1F` after `monitor_max_seconds` (5..60 s). The daemon
SHALL release the line at once when a ring arrives, SHALL end the hold without
a command when the line is closed by anyone else, and SHALL hand the line to an
answered SIP call without sending `FB 14 00 1F`.

#### Scenario: Disabled

- GIVEN `monitor_enabled=0`
- WHEN a street camera request arrives
- THEN no UART frame is sent and the request is refused with reason `disabled`

#### Scenario: Line busy

- GIVEN the feature is enabled and the line is open, a ring is in progress or
  a SIP call exists
- WHEN a street camera request arrives
- THEN no UART frame is sent and the request is refused with reason `busy`

#### Scenario: Hold expires

- GIVEN the feature is enabled and the line is idle
- WHEN a street camera request arrives
- THEN the daemon sends `FB 14 01 20` and reports `ON`
- AND after `monitor_max_seconds` sends `FB 14 00 1F` and reports `timeout`

#### Scenario: Ring during a hold

- GIVEN the street camera holds the line
- WHEN the panel reports `FB 11 00 1C`
- THEN the daemon sends `FB 14 00 1F` before handling the ring
- AND the ring flow continues as without the hold

#### Scenario: SIP call answered during a hold

- GIVEN the street camera holds the line
- WHEN a SIP call is established
- THEN the hold ends with reason `handover` and no `FB 14 00 1F` is sent
- AND the line is closed only when the SIP call ends

#### Scenario: Hall camera during a hold

- GIVEN the street camera holds the line and the hall camera is enabled
- WHEN a hall camera request arrives
- THEN the daemon sends `FB 17 01 23` and later `FB 17 00 22`

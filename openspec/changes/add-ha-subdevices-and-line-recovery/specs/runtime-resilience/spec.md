# Runtime-resilience delta

## ADDED Requirements

### Requirement: Start-up line recovery

Once after UART init the daemon SHALL send F1 OFF (`FB 17 00 22`). While a
street-camera hold owns the intercom line the daemon SHALL keep the marker
`/tmp/wibox-monitor-line`, removed however the hold ends. At start-up, if the
marker exists and no call is active, the daemon SHALL send `STOP_CALL` once;
the marker SHALL then be removed.

#### Scenario: Restart during a street-camera hold

- GIVEN the daemon stopped while a street-camera hold owned the line
- WHEN the daemon starts and no call is active
- THEN F1 OFF and one `STOP_CALL` are sent and the marker is removed

#### Scenario: Normal start

- GIVEN no marker exists
- WHEN the daemon starts
- THEN only F1 OFF is sent

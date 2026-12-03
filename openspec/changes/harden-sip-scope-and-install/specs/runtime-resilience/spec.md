# Runtime-resilience delta

## MODIFIED Requirements

### Requirement: Application supervision

`app_watchdog.sh` SHALL run the media daemon, append its output to the runtime
log and restart it indefinitely after exit, with a five-second default delay.
The logged exit status SHALL be the daemon's own status, and termination by a
signal SHALL be logged with the signal number and name.

#### Scenario: The daemon crashes

- GIVEN no OTA guard is active
- WHEN the supervised daemon exits
- THEN the exit is logged
- AND the daemon is restarted after the configured delay

#### Scenario: The daemon aborts

- GIVEN the daemon is supervised through `script(1)`
- WHEN it is killed by SIGABRT
- THEN the log reports code 134 and signal 6
- AND not a clean exit

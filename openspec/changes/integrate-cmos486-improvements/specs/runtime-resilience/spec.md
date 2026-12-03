# Runtime-resilience delta

## ADDED Requirements

### Requirement: Monotonic scheduling

Main-loop periodic work (NAT keep-alive, video-worker and line reconcile,
health checks) SHALL be timed with CLOCK_MONOTONIC so a wall-clock step does
not suspend it.

#### Scenario: NTP steps the clock back

- GIVEN the main loop is running
- WHEN the wall clock jumps backwards
- THEN periodic work keeps its interval

### Requirement: Audio capture silence recovery

While RTSP audio listeners are connected, a capture that stays at A-law zero
for 20 s SHALL be reported as a Health problem and, with
`audio_silence_recovery_enabled=1`, the audio engine SHALL be restarted once.
The board SHALL reboot only with `audio_silence_reboot_enabled=1`, after three
faults, and never during a SIP call or with the intercom line open.

#### Scenario: Silent capture with reboot disabled

- GIVEN `audio_silence_reboot_enabled=0`
- WHEN the capture stays silent
- THEN Health is PROBLEM and the board does not reboot

#### Scenario: Reboot deferred by a call

- GIVEN `audio_silence_reboot_enabled=1` and the intercom line open
- WHEN the third fault is reached
- THEN the reboot is deferred

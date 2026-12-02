# Developer-controls delta

## MODIFIED Requirements

### Requirement: Simulated DING parity

Developer Simulate DING SHALL feed the configured DING message through the
existing local control pipe and normal ring handler. It SHALL NOT send
START_CALL unless `developer_simulated_ding_opens_panel=1` (default 0, Home
Assistant switch), because START_CALL occupies the shared building line.

#### Scenario: A simulated ring is triggered

- GIVEN Developer Mode is ON
- WHEN the MQTT simulate-DING button is pressed
- THEN the control-pipe DING path runs
- AND normal media-state, snapshot, SIP-routing, timeout and call-event logic is reused

#### Scenario: Simulated ring on a real building

- GIVEN `developer_simulated_ding_opens_panel=0`
- WHEN a simulated DING runs
- THEN no START_CALL is sent and the panel line stays free

# Audio-media delta

## ADDED Requirements

### Requirement: Negotiated RTP source

During a SIP call the audio receiver SHALL play and parse DTMF only from RTP
whose source IP equals the negotiated remote media address. Other packets SHALL
be dropped and counted. The receive loop SHALL block in `poll()` with a bounded
timeout instead of busy polling.

#### Scenario: Injected RTP from another host

- GIVEN an established SIP call with the PBX
- WHEN another host sends RTP to the audio port
- THEN the packets are not played and cannot trigger DTMF

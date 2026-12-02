# RTSP-streaming delta

## MODIFIED Requirements

### Requirement: Idle listener does not open panel

An RTSP client MAY connect while no panel call exists. With the default
`rtsp_intercom_line_enabled=0`, RTSP SHALL NOT send START_CALL to obtain a
real camera image. Only when the user enables `rtsp_intercom_line_enabled`
MAY the daemon open the line while viewers are connected, bounded by a
refusal backoff and by `rtsp_intercom_line_max_seconds`, and it SHALL release
a line it opened when the last viewer leaves or the setting is turned off.

#### Scenario: RTSP connects while idle

- GIVEN no physical or daemon-opened panel context exists
- AND `rtsp_intercom_line_enabled=0`
- WHEN a video client enters PLAY
- THEN the stream may contain blue/static video
- AND no START_CALL is sent

#### Scenario: Opt-in line hold is turned off

- GIVEN the daemon opened the line for RTSP viewers
- WHEN Home Assistant turns `rtsp_intercom_line_enabled` off
- THEN STOP_CALL is sent and the line is not reopened for viewers

## ADDED Requirements

### Requirement: ONVIF audio backchannel

The server SHALL offer a sendonly PCMA `trackID=2` only while
`rtsp_backchannel_enabled=1` and only to clients that send an ONVIF
backchannel `Require` header or identify as go2rtc. Received RTP SHALL have
CSRC, extension and padding stripped and be reframed to the audio output frame
size through a bounded jitter buffer. The backchannel SHALL NOT send any
intercom command.

#### Scenario: Plain client

- GIVEN a client without a backchannel `Require` header
- WHEN it sends DESCRIBE
- THEN the SDP has no `trackID=2`

#### Scenario: Line closed

- GIVEN `rtsp_backchannel_requires_line=1` and no open intercom line
- WHEN a client sends backchannel audio
- THEN no frame is written to the speaker and no START_CALL is sent

#### Scenario: Line open

- GIVEN an open intercom line and no SIP RTP audio
- WHEN a client sends RTP with extension and padding
- THEN exact 160-byte PCMA frames of the payload reach the speaker

#### Scenario: SIP call owns the speaker

- GIVEN SIP RTP audio is active
- WHEN a client sends backchannel audio
- THEN its frames are dropped

### Requirement: UDP-only SETUP is refused

The server SHALL answer `461 Unsupported Transport` to a SETUP that requests
UDP without interleaved TCP.

#### Scenario: VLC-style UDP SETUP

- GIVEN a SETUP with `client_port` and no `interleaved`
- WHEN the server handles it
- THEN it replies 461 and the client may retry over TCP

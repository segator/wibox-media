# SIP calling delta

## ADDED Requirements

### Requirement: SIP peer allow-list

The daemon SHALL accept SIP requests and responses only from peers listed in
`sip_allowed_peers`. The default `auto` SHALL mean the IPv4 host of
`outgoing_call_target` while outgoing SIP calls are enabled, evaluated at
message time; with outgoing calls disabled `auto` SHALL match no host and the
daemon SHALL log a warning naming the setting to change. The list SHALL accept
IPv4 addresses, IPv4 CIDR blocks and `any`, and SHALL be settable from a Home
Assistant text entity. Requests from other peers SHALL be
answered 403 (ACK is never answered) and responses SHALL be ignored. When `auto`
cannot be resolved because the target host is not an IPv4 literal, the daemon
SHALL accept all peers and log a warning.

#### Scenario: Unknown LAN host sends an INVITE

- GIVEN `sip_allowed_peers=auto` and the target host is the PBX
- WHEN another LAN host sends an INVITE
- THEN the daemon answers 403
- AND no call, audio or panel context is started

#### Scenario: Outgoing calls are disabled and a talk-back host calls in

- GIVEN `sip_outgoing_call_enabled=0` and `sip_allowed_peers=auto`
- WHEN any host sends an INVITE
- THEN the daemon answers 403 and logs that `auto` matches nothing
- AND after the operator sets the talk-back host in Home Assistant its INVITE is handled

#### Scenario: Operator widens the list for a softphone

- GIVEN `sip_allowed_peers=auto,192.168.0.0/24`
- WHEN a softphone in that subnet calls the WiBox
- THEN the INVITE is handled normally

### Requirement: In-dialog request scoping

ACK, BYE, INFO and re-INVITE SHALL be processed only when Call-ID, the peer
From tag and our To tag match the current dialog; CANCEL SHALL match Call-ID and
From tag. Mismatching BYE, CANCEL and re-INVITE SHALL receive 481 without
changing call state. INFO SHALL be processed only during an established call.

#### Scenario: Out-of-dialog INFO with DTMF

- GIVEN no SIP call is established
- WHEN a peer sends SIP INFO with `Signal=#`
- THEN the daemon answers 481
- AND the door is not unlocked

#### Scenario: PBX re-INVITE during a call

- GIVEN an established incoming or outgoing call
- WHEN the PBX sends a re-INVITE with the dialog Call-ID and tags
- THEN the daemon answers 200 with SDP
- AND the call remains established

#### Scenario: Forged BYE

- GIVEN an established call
- WHEN a BYE arrives with the right Call-ID but a different From tag
- THEN the daemon answers 481
- AND the call remains established

### Requirement: Optional incoming auto-answer

`sip_incoming_calls_enabled` (default 1, Home Assistant switch) SHALL control whether new incoming
INVITEs are auto-answered. When disabled, new INVITEs SHALL receive 603 and
SHALL NOT cancel a pending outgoing call; in-dialog re-INVITEs SHALL still work.

#### Scenario: Incoming calls are disabled

- GIVEN `sip_incoming_calls_enabled=0`
- WHEN an allowed peer sends a new INVITE
- THEN the daemon answers 603 Decline
- AND no media is opened

### Requirement: Building-line guards for incoming calls

Because answering an incoming call sends START_CALL on the shared building
line, the daemon SHALL support two guards, both off by default and settable from
Home Assistant: `sip_incoming_requires_ring_ms` SHALL reject a new incoming
INVITE with 486 unless a panel ring happened within that many milliseconds and
the ring was not consumed (handset answer, panel hang-up or WiBox hang-up);
`sip_incoming_block_after_hangup_ms` SHALL reject a new incoming INVITE with 486
for that many milliseconds after the WiBox itself ended a SIP call. In-dialog
re-INVITEs SHALL never be rejected by these guards.

#### Scenario: Talk-back without a ring

- GIVEN `sip_incoming_requires_ring_ms=90000` and no panel ring in the last 90 s
- WHEN an allowed host sends a new INVITE
- THEN the daemon answers 486 and logs the reason
- AND no START_CALL is sent

#### Scenario: Client re-dials after the WiBox hung up

- GIVEN `sip_incoming_block_after_hangup_ms=10000`
- WHEN the WiBox hangs up after a door unlock and the client re-dials 23 ms later
- THEN the new INVITE is answered 486

# SIP calling delta

## ADDED Requirements

### Requirement: SIP peer allow-list

The daemon SHALL accept SIP requests and responses only from peers listed in
`sip_allowed_peers`. The default `auto` SHALL mean the IPv4 host of
`outgoing_call_target`, evaluated at message time. The list SHALL accept IPv4
addresses, IPv4 CIDR blocks and `any`. Requests from other peers SHALL be
answered 403 (ACK is never answered) and responses SHALL be ignored. When `auto`
cannot be resolved because the target host is not an IPv4 literal, the daemon
SHALL accept all peers and log a warning.

#### Scenario: Unknown LAN host sends an INVITE

- GIVEN `sip_allowed_peers=auto` and the target host is the PBX
- WHEN another LAN host sends an INVITE
- THEN the daemon answers 403
- AND no call, audio or panel context is started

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

`sip_incoming_calls_enabled` (default 1) SHALL control whether new incoming
INVITEs are auto-answered. When disabled, new INVITEs SHALL receive 603 and
SHALL NOT cancel a pending outgoing call; in-dialog re-INVITEs SHALL still work.

#### Scenario: Incoming calls are disabled

- GIVEN `sip_incoming_calls_enabled=0`
- WHEN an allowed peer sends a new INVITE
- THEN the daemon answers 603 Decline
- AND no media is opened

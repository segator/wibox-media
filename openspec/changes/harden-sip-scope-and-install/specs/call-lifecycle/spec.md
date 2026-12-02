# Call-lifecycle delta

## MODIFIED Requirements

### Requirement: Media-state compatibility

Call observability SHALL preserve the existing `media_state` contract. Its only
values SHALL remain `idle`, `ringing` and `established`. A panel ring SHALL keep
`media_state=ringing` until the handset answers, the panel hangs up, a SIP call
is established or the ring timeout expires; the result of an outgoing or
incoming SIP attempt that ends before answer SHALL NOT end the ring.

#### Scenario: Ringing does not depend on outgoing SIP

- GIVEN outgoing SIP calls are disabled
- WHEN the physical panel reports a ring
- THEN `media_state` becomes `ringing`
- AND remains `ringing` until the generic ringing timeout or another terminal event
- AND then becomes `idle`

#### Scenario: SIP media is established

- GIVEN an active call session
- WHEN SIP reports media established
- THEN `media_state` becomes `established`
- AND a terminal call event returns it to `idle`

#### Scenario: Outgoing SIP leg is rejected during a ring

- GIVEN a physical ring started an outgoing SIP call
- WHEN the SIP target answers 404
- THEN `media_state` stays `ringing` and a non-terminal `sip_failed` event is published
- AND the handset answer later returns it to `idle`

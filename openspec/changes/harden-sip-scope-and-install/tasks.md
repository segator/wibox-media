## 1. SIP scoping (review item 1)

- [x] 1.1 Peer allow-list module and config keys (`sip_allowed_peers`, `sip_incoming_calls_enabled`) — `make test-sip-acl`, `make test-config`
- [x] 1.2 In-dialog matching for ACK/BYE/CANCEL/INFO/re-INVITE — `make test-sip-calling`
- [x] 1.3 Out-of-dialog INFO ignored, ACL applied to requests/responses — `make test-sip-media-orchestration`
- [x] 1.4 RTP accepted only from the negotiated remote address — `make test-sip-media-orchestration`
- [ ] 1.5 Device: Asterisk incoming/outgoing call, re-INVITE, DTMF `#` in call; INFO from another host is rejected

## 2. #57-proof install (review item 2)

- [x] 2.1 `pack` pads the image; `check_image_header.sh` enforces size/magic/superblock/padding — `make test-image-tools`
- [ ] 2.2 CI: `make build` + `make verify-image` on a padded image
- [ ] 2.3 Device: padded image installs by `dd` and by `firmware_update --image`

## 3. Supervisor exit status (review item 4)

- [x] 3.1 Real exit status and signal logged — `make test-app-watchdog`

## 4. Keyframe on request (review item 5)

- [x] 4.1 RTCP PLI/FIR and SIP INFO `picture_fast_update` parsers — `make test-keyframe-request`
- [x] 4.2 Rate-limited FORCE_IDR wiring — `make test-sip-media-orchestration`
- [ ] 4.3 Device: peer PLI produces an IDR in the worker log

## 5. Updater hardening (review item 7)

- [x] 5.1 mlockall before erase, cramfs validation, partition-sized limit — `make test-firmware-update`
- [ ] 5.2 Device: OTA and `--image` install succeed with memory locked

## 6. Audio RX poll (review item 8)

- [x] 6.1 `poll()` with 20 ms timeout — `make test-sip-media-orchestration`
- [ ] 6.2 Device: two-way audio quality and CPU during a call

## 7. Boot policy (review items 9, 12)

- [x] 7.1 Telnet only as fallback or opt-in; configurable periodic reboot — `make test-boot-scripts`
- [ ] 7.2 Device: SSH boot without telnet; `/mnt/mtd/telnet_enabled` opt-in; crontab content

## 8. Field findings (Scrypted talk-back, outgoing SIP disabled)

- [x] 8.1 `auto` only with outgoing enabled, warning, HA text/switch for peers and incoming — `make test-sip-acl`, `make test-sip-media-orchestration`, `make test-mqtt`
- [x] 8.2 Ring survives SIP leg failure — `make test-sip-media-orchestration`, `make test-call-flow`
- [x] 8.3 Incoming ring guard and post-hang-up block, HA numbers — `make test-sip-media-orchestration`, `make test-runtime-config`
- [x] 8.4 Delayed hang-up after door unlock, HA number — `make test-sip-media-orchestration`
- [x] 8.5 Simulated DING does not open the panel by default, HA switch — `make test-sip-media-orchestration`
- [x] 8.6 Subscribe `call/hangup_on_door_unlock/set`; every discovery command topic subscribed — `make test-mqtt`
- [ ] 8.7 Device: real ring with SIP 404 keeps ringing; Scrypted talk-back allowed only within 90 s of a ring; re-dial after unlock refused; 5 s delayed hang-up; simulated DING leaves the line free; HA entities persist across reboot

## 9. Docs and validation

- [x] 9.1 Document new keys, files and behaviour
- [ ] 9.2 `openspec validate harden-sip-scope-and-install --strict` (CLI not available locally)
- [ ] 9.3 After acceptance: sync deltas, add `openspec/test-coverage.tsv` rows for new scenarios and archive

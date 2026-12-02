# Tasks

## 1. Specify

- [x] 1.1 Define the configurable SDP profile-level-id and its default.

## 2. Implement

- [x] 2.1 Parse and validate `video_h264_profile_level_id`.
- [x] 2.2 Use it in SIP offer SDP and RTSP DESCRIBE SDP.

## 3. Tests

- [x] 3.1 SDP builder emits configured value and rejects invalid values.
- [x] 3.2 Config parser default and override.

## 4. Verify and Deploy

- [ ] 4.1 Build firmware image in CI.
- [ ] 4.2 Test `4d401e` against Asterisk + SIP Core (browser and iOS app) on a WiBox.

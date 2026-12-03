# Delta for Video Media

## ADDED Requirements

### Requirement: Advertised H.264 profile

SIP offer SDP and RTSP DESCRIBE SDP SHALL advertise the H.264
`profile-level-id` from `video_h264_profile_level_id`, defaulting to `42e01e`.
Values that are not exactly six hexadecimal digits SHALL be ignored and the
previous value kept.

#### Scenario: Operator advertises the real encoder profile

- GIVEN `video_h264_profile_level_id=4d401e` and video is enabled
- WHEN the daemon builds a SIP offer or answers RTSP DESCRIBE
- THEN the H.264 fmtp line contains `profile-level-id=4d401e`

#### Scenario: Invalid value is configured

- GIVEN `video_h264_profile_level_id=main`
- WHEN the configuration loads
- THEN SDP keeps advertising `42e01e`

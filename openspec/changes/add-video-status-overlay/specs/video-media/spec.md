# Video-media delta

## ADDED Requirements

### Requirement: Video status overlay

When `video_osd_status_enabled` is on, the video worker SHALL burn a text band
into the H.264 main stream with the encoder's hardware OSD: the idle text while
the intercom line is closed, the connecting text for `video_osd_connecting_ms`
after the line opens (whoever opens it), and no band afterwards; a hall-camera
switch while the line is open SHALL NOT show the connecting text again. Texts SHALL be UTF-8, limited to 32
characters, with unsupported characters drawn as `?`. A failing OSD call SHALL
disable the overlay for the daemon run without affecting video or calls, and
with the overlay off the OSD hardware SHALL NOT be touched.

#### Scenario: Line closed

- GIVEN the overlay is enabled
- WHEN video is streamed while the intercom line is closed
- THEN the main stream carries the idle text band

#### Scenario: Line opens

- GIVEN the overlay is enabled
- WHEN any owner opens the intercom line
- THEN the connecting text is shown for `video_osd_connecting_ms`
- AND the band is removed afterwards

#### Scenario: OSD failure

- GIVEN an OSD call fails
- WHEN the overlay would change
- THEN the failure is logged once and the overlay stays off for the run
- AND video and calls continue

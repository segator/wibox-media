# Design: Video Status Overlay

## Where the overlay attaches

The video worker (`video_rtp_bridge.c`, run in a forked process) opens
`gadi_sys`, `gadi_vi`, `gadi_vout` and `gadi_venc`, then drives stream 0
(688x576 H.264, sent over SIP RTP and RTSP). The GADI OSD API has one plane per
stream ("plane index means stream index") with three areas each. The overlay
uses plane 0 / area 0, so it is encoded into exactly the stream viewers get.

Per change the worker calls `gadi_osd_set_area_params` (disable, resize),
`gadi_osd_load_bitmap` (RGB32 band) and `gadi_osd_set_area_params` (enable);
hiding is one `set_area_params` with `enable=0`. `gadi_osd_init`/`open` run
lazily the first time a band is needed.

## Daemon to worker

`set_call_active_status()` is the single setter of the line state for every
owner, so it calls `video_osd_notify_line(open)`. The notify functions write a
few fields into an anonymous `MAP_SHARED` page created before the first worker
fork, under a seqlock (process-local mutex for writers, sequence counter for
the reader). The worker reads a snapshot once per captured frame and computes
the desired overlay:

```text
disabled                         -> none
line closed                      -> idle text
line open, < connecting_ms ago   -> connecting text
line open, later                 -> none
```

Only transitions count: a repeated open keeps the original deadline. A hall
camera switch is not a line open and does not show the connecting text again
(the daemon does not call `video_osd_notify_source_changed()`).

## Rendering

UTF-8 is decoded (invalid sequences become U+FFFD), truncated to 32 characters,
mapped to glyphs (unsupported code points use `?`) and drawn 2x into a
24 px band, width `16 * chars + 16` rounded up to 32 px (max 544 px). The band
is rendered only when the state or the text changes and freed after loading.

## Failure handling

The worker driver latches `failed` on the first backend error, closes the
backend and sets `backend_failed` in the shared page so later workers stay off
for the rest of the daemon run. A worker killed with a band on screen leaves
`area_visible` set, and the next worker hides it even if the overlay is now
disabled.

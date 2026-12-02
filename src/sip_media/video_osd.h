#ifndef WIBOX_VIDEO_OSD_H
#define WIBOX_VIDEO_OSD_H

/*
 * Video status overlay: a small text band burned into the H.264 main stream by
 * the encoder's hardware OSD, so SIP/RTSP viewers can tell "no call" (the
 * plain blue picture the SoC encodes while the intercom line is closed) and
 * "camera starting" (the 1-3 s of blue after START_CALL) from real video.
 *
 * Split in three parts:
 *   - daemon side: video_osd_setup/configure/set_text/notify_*; they only
 *     store a few values in a shared memory page (no I/O, never blocks), so
 *     they are safe on the UART/SIP paths;
 *   - pure logic: UTF-8 decoding, text rendering and the overlay state
 *     machine, all host-testable;
 *   - worker side: video_osd_driver_* runs in the forked video worker and
 *     applies the desired overlay through a backend (GADI OSD on the device,
 *     a stub in host tests). Any backend failure disables the overlay for the
 *     rest of the daemon run; video and calls are never affected.
 */

#include <stddef.h>
#include <stdint.h>

#define VIDEO_OSD_TEXT_MAX_CHARS 32
#define VIDEO_OSD_TEXT_MAX_BYTES 128 /* UTF-8 storage including the NUL */
#define VIDEO_OSD_CONNECTING_MS_DEFAULT 3000
#define VIDEO_OSD_CONNECTING_MS_MAX 15000
#define VIDEO_OSD_TEXT_IDLE_DEFAULT "No call"
#define VIDEO_OSD_TEXT_CONNECTING_DEFAULT "Connecting camera\xE2\x80\xA6"

/* Band geometry: 8x8 glyphs scaled 2x, padded, width aligned to 32 px. */
#define VIDEO_OSD_SCALE 2
#define VIDEO_OSD_PAD_X 8
#define VIDEO_OSD_PAD_Y 4
#define VIDEO_OSD_OFFSET_X 16
#define VIDEO_OSD_OFFSET_Y 16
#define VIDEO_OSD_MAX_WIDTH 544
#define VIDEO_OSD_HEIGHT 24

typedef enum {
    VIDEO_OSD_OVERLAY_NONE = 0,
    VIDEO_OSD_OVERLAY_IDLE = 1,
    VIDEO_OSD_OVERLAY_CONNECTING = 2,
} video_osd_overlay_t;

/* ---- Daemon side ------------------------------------------------------- */

/* Allocate the page shared with video workers. Call once, before any fork. */
int video_osd_setup(void);
/* Release the page (daemon exit, tests). Later calls are no-ops until setup. */
void video_osd_teardown(void);
int clamp_video_osd_connecting_ms(int value_ms);
void video_osd_configure(int enabled, int connecting_ms);
/* which is VIDEO_OSD_OVERLAY_IDLE or VIDEO_OSD_OVERLAY_CONNECTING. */
void video_osd_set_text(video_osd_overlay_t which, const char* utf8);
/*
 * Generic line-state notification: call on every intercom line open/close,
 * whoever owns it. Only transitions matter; a repeated open keeps the
 * original connecting deadline.
 */
void video_osd_notify_line(int open);
void video_osd_notify_line_at(int open, uint32_t now_ms);
/* The analogue source switched while the line stays open (e.g. hall camera):
 * show the connecting text again. */
void video_osd_notify_source_changed(void);
void video_osd_notify_source_changed_at(uint32_t now_ms);
uint32_t video_osd_now_ms(void);

/* ---- Pure logic -------------------------------------------------------- */

video_osd_overlay_t video_osd_desired(int enabled, int line_open,
                                      uint32_t opened_at_ms, int connecting_ms,
                                      uint32_t now_ms);
/*
 * Decode UTF-8 into code points: at most max_chars are written; invalid or
 * truncated sequences become U+FFFD. Returns the number written.
 */
int video_osd_utf8_decode(const char* text, uint32_t* out, int max_chars);
/* Copy text, keeping at most VIDEO_OSD_TEXT_MAX_CHARS whole characters and
 * never splitting a UTF-8 sequence. */
void video_osd_text_normalize(const char* in, char* out, size_t out_size);
/* Strict check for a text received from Home Assistant: trims surrounding
 * ASCII whitespace, then rejects invalid UTF-8, control characters and texts
 * longer than VIDEO_OSD_TEXT_MAX_CHARS characters (or out_size bytes).
 * Returns 0 and writes the trimmed text, or -1 and leaves out untouched.
 * An empty result is valid (it means "no band"). */
int video_osd_text_validate(const char* in, char* out, size_t out_size);
/* Glyph rows for a code point, or the '?' glyph when unsupported. */
const unsigned char* video_osd_glyph(uint32_t cp);

typedef struct {
    uint16_t width;
    uint16_t height;
    uint16_t pitch;   /* bytes per row */
    uint8_t* pixels;  /* B,G,R,A per pixel (GADI_OSD_BitMapRGB32T) */
} video_osd_bitmap_t;

/* Render text into a newly allocated band. Returns 0, or -1 when the text is
 * empty or memory runs out. */
int video_osd_render(const char* utf8, video_osd_bitmap_t* out);
void video_osd_bitmap_free(video_osd_bitmap_t* bitmap);

/* ---- Worker side ------------------------------------------------------- */

typedef struct {
    int (*open)(void* ctx);
    int (*show)(void* ctx, const video_osd_bitmap_t* bitmap);
    int (*hide)(void* ctx);
    void (*close)(void* ctx);
    void* ctx;
} video_osd_backend_t;

typedef struct {
    video_osd_backend_t backend;
    int opened;
    int failed;
    video_osd_overlay_t shown;
    uint32_t shown_text_gen;
} video_osd_driver_t;

void video_osd_driver_init(video_osd_driver_t* driver, const video_osd_backend_t* backend);
/* Cheap: call once per captured frame. Applies the desired overlay. */
void video_osd_driver_tick(video_osd_driver_t* driver, uint32_t now_ms);
/* Hide the overlay and release the backend (worker exit). */
void video_osd_driver_stop(video_osd_driver_t* driver);
/* 1 once any backend call failed during this daemon run. */
int video_osd_backend_failed(void);

#endif

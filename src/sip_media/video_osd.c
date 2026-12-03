#include "video_osd.h"
#include "video_osd_font.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS MAP_ANON
#endif

/*
 * State shared between the daemon (writer) and forked video workers (reader).
 * One anonymous MAP_SHARED page, created before the first fork, so a line
 * change reaches a running worker without pipes, locks or syscalls. Writers
 * serialise on a process-local mutex and bump seq around each update
 * (seqlock); the worker retries a torn read on the next frame.
 */
typedef struct {
    volatile uint32_t seq;
    volatile int backend_failed;
    /* Set while an overlay may be on screen, so a worker that replaces one
     * killed mid-overlay clears it even when the feature is now off. */
    volatile int area_visible;
    int enabled;
    int connecting_ms;
    int line_open;
    uint32_t opened_at_ms;
    uint32_t text_gen;
    char text[2][VIDEO_OSD_TEXT_MAX_BYTES];
} video_osd_shared_t;

static video_osd_shared_t* osd_shared;
static pthread_mutex_t osd_write_mutex = PTHREAD_MUTEX_INITIALIZER;

uint32_t video_osd_now_ms(void) {
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint32_t)((unsigned long long)ts.tv_sec * 1000ULL +
                      (unsigned long long)ts.tv_nsec / 1000000ULL);
}

static void write_begin(void) {
    pthread_mutex_lock(&osd_write_mutex);
    osd_shared->seq++;
    __sync_synchronize();
}

static void write_end(void) {
    __sync_synchronize();
    osd_shared->seq++;
    pthread_mutex_unlock(&osd_write_mutex);
}

int video_osd_setup(void) {
    void* page;

    if (osd_shared) {
        return 0;
    }
    page = mmap(NULL, sizeof(video_osd_shared_t), PROT_READ | PROT_WRITE,
                MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED) {
        return -1;
    }
    memset(page, 0, sizeof(video_osd_shared_t));
    osd_shared = (video_osd_shared_t*)page;
    osd_shared->connecting_ms = VIDEO_OSD_CONNECTING_MS_DEFAULT;
    snprintf(osd_shared->text[0], VIDEO_OSD_TEXT_MAX_BYTES, "%s",
             VIDEO_OSD_TEXT_IDLE_DEFAULT);
    snprintf(osd_shared->text[1], VIDEO_OSD_TEXT_MAX_BYTES, "%s",
             VIDEO_OSD_TEXT_CONNECTING_DEFAULT);
    return 0;
}

void video_osd_teardown(void) {
    if (!osd_shared) return;
    munmap((void*)osd_shared, sizeof(video_osd_shared_t));
    osd_shared = NULL;
}

int clamp_video_osd_connecting_ms(int value_ms) {
    if (value_ms < 0) return 0;
    if (value_ms > VIDEO_OSD_CONNECTING_MS_MAX) return VIDEO_OSD_CONNECTING_MS_MAX;
    return value_ms;
}

void video_osd_configure(int enabled, int connecting_ms) {
    if (!osd_shared) return;
    write_begin();
    osd_shared->enabled = enabled ? 1 : 0;
    osd_shared->connecting_ms = clamp_video_osd_connecting_ms(connecting_ms);
    write_end();
}

void video_osd_set_text(video_osd_overlay_t which, const char* utf8) {
    char normalized[VIDEO_OSD_TEXT_MAX_BYTES];
    int slot;

    if (!osd_shared) return;
    if (which == VIDEO_OSD_OVERLAY_IDLE) {
        slot = 0;
    } else if (which == VIDEO_OSD_OVERLAY_CONNECTING) {
        slot = 1;
    } else {
        return;
    }
    video_osd_text_normalize(utf8 ? utf8 : "", normalized, sizeof(normalized));
    write_begin();
    if (strcmp(osd_shared->text[slot], normalized) != 0) {
        memcpy(osd_shared->text[slot], normalized, sizeof(normalized));
        osd_shared->text_gen++;
    }
    write_end();
}

void video_osd_notify_line_at(int open, uint32_t now_ms) {
    if (!osd_shared) return;
    write_begin();
    if (open && !osd_shared->line_open) {
        osd_shared->line_open = 1;
        osd_shared->opened_at_ms = now_ms;
    } else if (!open && osd_shared->line_open) {
        osd_shared->line_open = 0;
    }
    write_end();
}

void video_osd_notify_line(int open) {
    video_osd_notify_line_at(open, video_osd_now_ms());
}

void video_osd_notify_source_changed_at(uint32_t now_ms) {
    if (!osd_shared) return;
    write_begin();
    if (osd_shared->line_open) {
        osd_shared->opened_at_ms = now_ms;
    }
    write_end();
}

void video_osd_notify_source_changed(void) {
    video_osd_notify_source_changed_at(video_osd_now_ms());
}

int video_osd_backend_failed(void) {
    return osd_shared ? osd_shared->backend_failed : 0;
}

static int read_snapshot(video_osd_shared_t* out) {
    int attempt;

    if (!osd_shared) return -1;
    for (attempt = 0; attempt < 4; attempt++) {
        uint32_t before = osd_shared->seq;

        __sync_synchronize();
        if (before & 1U) continue;
        memcpy(out, (const void*)osd_shared, sizeof(*out));
        __sync_synchronize();
        if (osd_shared->seq == before) return 0;
    }
    return -1;
}

/* ---- Pure logic -------------------------------------------------------- */

video_osd_overlay_t video_osd_desired(int enabled, int line_open,
                                      uint32_t opened_at_ms, int connecting_ms,
                                      uint32_t now_ms) {
    if (!enabled) return VIDEO_OSD_OVERLAY_NONE;
    if (!line_open) return VIDEO_OSD_OVERLAY_IDLE;
    /* Unsigned subtraction keeps working across the 49-day wrap. */
    if (connecting_ms > 0 && (uint32_t)(now_ms - opened_at_ms) < (uint32_t)connecting_ms) {
        return VIDEO_OSD_OVERLAY_CONNECTING;
    }
    return VIDEO_OSD_OVERLAY_NONE;
}

/* One UTF-8 character: returns bytes consumed (0 at the terminator). Invalid,
 * overlong, surrogate or truncated sequences consume one byte as U+FFFD. */
static int utf8_next(const unsigned char* s, uint32_t* cp) {
    uint32_t value;
    uint32_t min;
    int len;
    int i;

    if (s[0] == 0) return 0;
    if (s[0] < 0x80) {
        *cp = s[0];
        return 1;
    }
    if ((s[0] & 0xE0) == 0xC0) {
        len = 2; value = s[0] & 0x1F; min = 0x80;
    } else if ((s[0] & 0xF0) == 0xE0) {
        len = 3; value = s[0] & 0x0F; min = 0x800;
    } else if ((s[0] & 0xF8) == 0xF0) {
        len = 4; value = s[0] & 0x07; min = 0x10000;
    } else {
        *cp = 0xFFFD;
        return 1;
    }
    for (i = 1; i < len; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *cp = 0xFFFD;
            return 1;
        }
        value = (value << 6) | (s[i] & 0x3F);
    }
    if (value < min || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
        *cp = 0xFFFD;
        return 1;
    }
    *cp = value;
    return len;
}

int video_osd_utf8_decode(const char* text, uint32_t* out, int max_chars) {
    const unsigned char* s = (const unsigned char*)text;
    int count = 0;

    if (!s || !out) return 0;
    while (count < max_chars) {
        uint32_t cp;
        int used = utf8_next(s, &cp);

        if (used == 0) break;
        out[count++] = cp;
        s += used;
    }
    return count;
}

void video_osd_text_normalize(const char* in, char* out, size_t out_size) {
    const unsigned char* s = (const unsigned char*)(in ? in : "");
    size_t pos = 0;
    int chars = 0;

    if (!out || out_size == 0) return;
    while (chars < VIDEO_OSD_TEXT_MAX_CHARS) {
        uint32_t cp;
        int used = utf8_next(s, &cp);

        if (used == 0) break;
        if (cp == 0xFFFD && used == 1 && s[0] >= 0x80) {
            /* Store invalid bytes as '?' so the echoed text stays valid UTF-8. */
            if (pos + 1 >= out_size) break;
            out[pos++] = '?';
        } else {
            if (pos + (size_t)used >= out_size) break;
            memcpy(out + pos, s, (size_t)used);
            pos += (size_t)used;
        }
        s += used;
        chars++;
    }
    out[pos] = '\0';
}

static int is_ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

int video_osd_text_validate(const char* in, char* out, size_t out_size) {
    const unsigned char* start;
    const unsigned char* end;
    const unsigned char* s;
    int chars = 0;
    size_t len;

    if (!in || !out || out_size == 0) return -1;
    start = (const unsigned char*)in;
    while (is_ascii_space(*start)) start++;
    end = start + strlen((const char*)start);
    while (end > start && is_ascii_space(end[-1])) end--;
    len = (size_t)(end - start);
    if (len >= out_size) return -1;

    s = start;
    while (s < end) {
        uint32_t cp;
        int used = utf8_next(s, &cp);

        /* utf8_next stops at NUL only, so a sequence must also end before
         * the trimmed end (it always does: trimmed bytes are ASCII). */
        if (used == 0 || cp == 0xFFFD) return -1;
        if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F)) return -1;
        if (++chars > VIDEO_OSD_TEXT_MAX_CHARS) return -1;
        s += used;
    }
    memcpy(out, start, len);
    out[len] = '\0';
    return 0;
}

const unsigned char* video_osd_glyph(uint32_t cp) {
    if (cp >= 0x20 && cp <= 0x7E) return video_osd_font_ascii[cp - 0x20];
    if (cp >= 0xA0 && cp <= 0xFF) return video_osd_font_latin1[cp - 0xA0];
    if (cp == 0x2026) return video_osd_font_ellipsis;
    return video_osd_font_ascii['?' - 0x20];
}

static void fill_pixel(uint8_t* px, uint8_t level, uint8_t alpha) {
    px[0] = level; /* B */
    px[1] = level; /* G */
    px[2] = level; /* R */
    px[3] = alpha;
}

int video_osd_render(const char* utf8, video_osd_bitmap_t* out) {
    uint32_t cps[VIDEO_OSD_TEXT_MAX_CHARS];
    int count;
    int width;
    int x;
    int y;
    int i;
    size_t bytes;

    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    count = video_osd_utf8_decode(utf8, cps, VIDEO_OSD_TEXT_MAX_CHARS);
    if (count <= 0) return -1;

    width = count * VIDEO_OSD_FONT_W * VIDEO_OSD_SCALE + 2 * VIDEO_OSD_PAD_X;
    width = (width + 31) & ~31;
    if (width > VIDEO_OSD_MAX_WIDTH) width = VIDEO_OSD_MAX_WIDTH;
    bytes = (size_t)width * VIDEO_OSD_HEIGHT * 4U;
    out->pixels = (uint8_t*)malloc(bytes);
    if (!out->pixels) return -1;
    out->width = (uint16_t)width;
    out->height = VIDEO_OSD_HEIGHT;
    out->pitch = (uint16_t)(width * 4);

    /* Semi-opaque black band, opaque white text. */
    for (i = 0; i < width * VIDEO_OSD_HEIGHT; i++) {
        fill_pixel(out->pixels + (size_t)i * 4U, 0x00, 0xC0);
    }
    for (i = 0; i < count; i++) {
        const unsigned char* glyph = video_osd_glyph(cps[i]);
        int origin_x = VIDEO_OSD_PAD_X + i * VIDEO_OSD_FONT_W * VIDEO_OSD_SCALE;

        for (y = 0; y < VIDEO_OSD_FONT_H * VIDEO_OSD_SCALE; y++) {
            unsigned char row = glyph[y / VIDEO_OSD_SCALE];

            for (x = 0; x < VIDEO_OSD_FONT_W * VIDEO_OSD_SCALE; x++) {
                if (row & (1U << (x / VIDEO_OSD_SCALE))) {
                    fill_pixel(out->pixels +
                                   (size_t)(VIDEO_OSD_PAD_Y + y) * out->pitch +
                                   (size_t)(origin_x + x) * 4U,
                               0xFF, 0xFF);
                }
            }
        }
    }
    return 0;
}

void video_osd_bitmap_free(video_osd_bitmap_t* bitmap) {
    if (!bitmap) return;
    free(bitmap->pixels);
    memset(bitmap, 0, sizeof(*bitmap));
}

/* ---- Worker side ------------------------------------------------------- */

void video_osd_driver_init(video_osd_driver_t* driver, const video_osd_backend_t* backend) {
    if (!driver) return;
    memset(driver, 0, sizeof(*driver));
    if (backend) driver->backend = *backend;
}

static void driver_fail(video_osd_driver_t* driver, const char* step) {
    driver->failed = 1;
    if (osd_shared) osd_shared->backend_failed = 1;
    fprintf(stderr, "[OSD] %s failed; status overlay disabled for this run\n", step);
    if (driver->opened && driver->backend.close) {
        driver->backend.close(driver->backend.ctx);
    }
    driver->opened = 0;
}

void video_osd_driver_tick(video_osd_driver_t* driver, uint32_t now_ms) {
    video_osd_shared_t snap;
    video_osd_overlay_t want;
    video_osd_bitmap_t bitmap;

    if (!driver || driver->failed) return;
    if (read_snapshot(&snap) != 0) return;
    if (snap.backend_failed) {
        driver->failed = 1; /* an earlier worker already gave up */
        return;
    }
    want = video_osd_desired(snap.enabled, snap.line_open, snap.opened_at_ms,
                             snap.connecting_ms, now_ms);
    if (want == driver->shown &&
        (want == VIDEO_OSD_OVERLAY_NONE ? !snap.area_visible || driver->opened
                                        : snap.text_gen == driver->shown_text_gen)) {
        return;
    }
    if (!driver->opened) {
        if (want == VIDEO_OSD_OVERLAY_NONE && !snap.area_visible) {
            return; /* nothing on screen: never touch the OSD hardware */
        }
        if (!driver->backend.open || driver->backend.open(driver->backend.ctx) != 0) {
            driver_fail(driver, "open");
            return;
        }
        driver->opened = 1;
    }
    if (want == VIDEO_OSD_OVERLAY_NONE) {
        if (driver->backend.hide && driver->backend.hide(driver->backend.ctx) != 0) {
            driver_fail(driver, "hide");
            return;
        }
        osd_shared->area_visible = 0;
        driver->shown = VIDEO_OSD_OVERLAY_NONE;
        return;
    }
    if (video_osd_render(snap.text[want == VIDEO_OSD_OVERLAY_IDLE ? 0 : 1], &bitmap) != 0) {
        /* Empty text: this state shows nothing. */
        if (driver->backend.hide && driver->backend.hide(driver->backend.ctx) != 0) {
            driver_fail(driver, "hide");
            return;
        }
        osd_shared->area_visible = 0;
    } else {
        int rc = driver->backend.show ? driver->backend.show(driver->backend.ctx, &bitmap) : -1;

        video_osd_bitmap_free(&bitmap);
        /* Mark before checking rc: a failed show may have left it enabled. */
        osd_shared->area_visible = 1;
        if (rc != 0) {
            driver_fail(driver, "show");
            return;
        }
    }
    driver->shown = want;
    driver->shown_text_gen = snap.text_gen;
}

void video_osd_driver_stop(video_osd_driver_t* driver) {
    if (!driver || !driver->opened) return;
    if (driver->backend.hide && driver->backend.hide(driver->backend.ctx) == 0 && osd_shared) {
        osd_shared->area_visible = 0;
    }
    if (driver->backend.close) driver->backend.close(driver->backend.ctx);
    driver->opened = 0;
    driver->shown = VIDEO_OSD_OVERLAY_NONE;
}

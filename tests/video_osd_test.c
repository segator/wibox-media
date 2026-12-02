/*
 * Host tests for the video status overlay: state machine, UTF-8 handling,
 * text rendering and the worker driver with a stubbed OSD backend.
 */
#include "video_osd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        failures++; \
    } \
} while (0)

/* ---- Stub backend ------------------------------------------------------ */

typedef struct {
    int opens, shows, hides, closes;
    int fail_open, fail_show, fail_hide;
    uint16_t last_width;
    int last_text_pixels;
} stub_t;

static int stub_open(void* ctx) {
    stub_t* s = ctx;
    s->opens++;
    return s->fail_open ? -1 : 0;
}

static int count_text_pixels(const video_osd_bitmap_t* b) {
    int count = 0;
    int i;

    for (i = 0; i < b->width * b->height; i++) {
        if (b->pixels[i * 4 + 2] == 0xFF) count++;
    }
    return count;
}

static int stub_show(void* ctx, const video_osd_bitmap_t* bitmap) {
    stub_t* s = ctx;
    s->shows++;
    s->last_width = bitmap->width;
    s->last_text_pixels = count_text_pixels(bitmap);
    return s->fail_show ? -1 : 0;
}

static int stub_hide(void* ctx) {
    stub_t* s = ctx;
    s->hides++;
    return s->fail_hide ? -1 : 0;
}

static void stub_close(void* ctx) {
    ((stub_t*)ctx)->closes++;
}

static void driver_with_stub(video_osd_driver_t* driver, stub_t* stub) {
    video_osd_backend_t backend = {stub_open, stub_show, stub_hide, stub_close, stub};

    memset(stub, 0, sizeof(*stub));
    video_osd_driver_init(driver, &backend);
}

/* Fresh shared page with the given configuration. */
static void fresh(int enabled, int connecting_ms) {
    video_osd_teardown();
    CHECK(video_osd_setup() == 0);
    CHECK(video_osd_setup() == 0); /* idempotent */
    video_osd_configure(enabled, connecting_ms);
}

/* ---- Tests ------------------------------------------------------------- */

static void test_state_machine(void) {
    CHECK(video_osd_desired(0, 0, 0, 3000, 100) == VIDEO_OSD_OVERLAY_NONE);
    CHECK(video_osd_desired(0, 1, 0, 3000, 100) == VIDEO_OSD_OVERLAY_NONE);
    CHECK(video_osd_desired(1, 0, 0, 3000, 100) == VIDEO_OSD_OVERLAY_IDLE);
    CHECK(video_osd_desired(1, 1, 1000, 3000, 1000) == VIDEO_OSD_OVERLAY_CONNECTING);
    CHECK(video_osd_desired(1, 1, 1000, 3000, 3999) == VIDEO_OSD_OVERLAY_CONNECTING);
    CHECK(video_osd_desired(1, 1, 1000, 3000, 4000) == VIDEO_OSD_OVERLAY_NONE);
    CHECK(video_osd_desired(1, 1, 1000, 0, 1000) == VIDEO_OSD_OVERLAY_NONE);
    /* Monotonic clock wrap (uint32 ms) keeps the deadline. */
    CHECK(video_osd_desired(1, 1, 0xFFFFFF00U, 3000, 0x00000100U) ==
          VIDEO_OSD_OVERLAY_CONNECTING);
    CHECK(video_osd_desired(1, 1, 0xFFFFFF00U, 3000, 0x00000C00U) ==
          VIDEO_OSD_OVERLAY_NONE);

    CHECK(clamp_video_osd_connecting_ms(-1) == 0);
    CHECK(clamp_video_osd_connecting_ms(3000) == 3000);
    CHECK(clamp_video_osd_connecting_ms(99999) == VIDEO_OSD_CONNECTING_MS_MAX);
}

static void test_utf8(void) {
    uint32_t cps[40];
    int n;

    n = video_osd_utf8_decode("Sem chamada", cps, 40);
    CHECK(n == 11);
    CHECK(cps[0] == 'S' && cps[10] == 'a');

    /* Portuguese sample: a-circumflex (2 bytes) and the ellipsis (3 bytes). */
    n = video_osd_utf8_decode("A ligar c\xC3\xA2mara\xE2\x80\xA6", cps, 40);
    CHECK(n == 15);
    CHECK(cps[9] == 0xE2);
    CHECK(cps[14] == 0x2026);

    n = video_osd_utf8_decode("\xC3\xA7\xC3\xB5\xC3\x91", cps, 40);   /* c-cedilla o-tilde N-tilde */
    CHECK(n == 3 && cps[0] == 0xE7 && cps[1] == 0xF5 && cps[2] == 0xD1);

    /* 4-byte sequence decodes; its glyph is unsupported. */
    n = video_osd_utf8_decode("\xF0\x9F\x94\x94", cps, 40);
    CHECK(n == 1 && cps[0] == 0x1F514);

    /* Invalid lead byte, bad continuation, overlong, surrogate, truncated. */
    n = video_osd_utf8_decode("\xFF" "a", cps, 40);
    CHECK(n == 2 && cps[0] == 0xFFFD && cps[1] == 'a');
    n = video_osd_utf8_decode("\xC3" "a", cps, 40);
    CHECK(n == 2 && cps[0] == 0xFFFD && cps[1] == 'a');
    n = video_osd_utf8_decode("\xC0\x80", cps, 40);
    CHECK(n == 2 && cps[0] == 0xFFFD);
    n = video_osd_utf8_decode("\xED\xA0\x80", cps, 40);
    CHECK(cps[0] == 0xFFFD);
    n = video_osd_utf8_decode("\xE2\x80", cps, 40);
    CHECK(n == 2 && cps[0] == 0xFFFD);

    /* Truncation and degenerate arguments. */
    n = video_osd_utf8_decode("abcdef", cps, 3);
    CHECK(n == 3 && cps[2] == 'c');
    CHECK(video_osd_utf8_decode(NULL, cps, 3) == 0);
    CHECK(video_osd_utf8_decode("a", NULL, 3) == 0);
    CHECK(video_osd_utf8_decode("", cps, 3) == 0);
}

static void test_normalize(void) {
    char out[VIDEO_OSD_TEXT_MAX_BYTES];
    char small[4];
    char long_text[80];
    uint32_t cps[40];

    memset(long_text, 'x', 40);
    long_text[40] = '\0';
    video_osd_text_normalize(long_text, out, sizeof(out));
    CHECK(strlen(out) == VIDEO_OSD_TEXT_MAX_CHARS);

    /* 32 two-byte characters fit (64 bytes); the 33rd is dropped. */
    long_text[0] = '\0';
    {
        char accents[80] = "";
        int i;
        for (i = 0; i < 33; i++) strcat(accents, "\xC3\xA3");
        video_osd_text_normalize(accents, out, sizeof(out));
        CHECK(strlen(out) == 64);
        CHECK(video_osd_utf8_decode(out, cps, 40) == 32);
    }

    /* Never split a multi-byte sequence when the buffer is short. */
    video_osd_text_normalize("a\xE2\x80\xA6", small, sizeof(small));
    CHECK(strcmp(small, "a") == 0);
    video_osd_text_normalize("ab\xFF", small, 3);
    CHECK(strcmp(small, "ab") == 0);

    /* Invalid bytes are stored as '?', so the echoed text is valid UTF-8. */
    video_osd_text_normalize("a\xFF" "b", out, sizeof(out));
    CHECK(strcmp(out, "a?b") == 0);

    video_osd_text_normalize(NULL, out, sizeof(out));
    CHECK(out[0] == '\0');
    video_osd_text_normalize("x", NULL, 4);
    video_osd_text_normalize("x", out, 0);
}

static void test_validate(void) {
    char out[VIDEO_OSD_TEXT_MAX_BYTES];
    char small[4];
    char text[80];
    int i;

    strcpy(out, "old");
    CHECK(video_osd_text_validate("  A ligar c\xC3\xA2mara\xE2\x80\xA6\t", out,
                                  sizeof(out)) == 0);
    CHECK(strcmp(out, "A ligar c\xC3\xA2mara\xE2\x80\xA6") == 0);
    CHECK(video_osd_text_validate("   ", out, sizeof(out)) == 0);
    CHECK(out[0] == '\0');

    /* Rejections leave the output untouched. */
    strcpy(out, "old");
    CHECK(video_osd_text_validate("a\xFF" "b", out, sizeof(out)) == -1);
    CHECK(video_osd_text_validate("a\xC3", out, sizeof(out)) == -1);
    CHECK(video_osd_text_validate("a\xED\xA0\x80", out, sizeof(out)) == -1);
    CHECK(video_osd_text_validate("a\x01" "b", out, sizeof(out)) == -1);
    CHECK(video_osd_text_validate("a\xC2\x85" "b", out, sizeof(out)) == -1);
    CHECK(video_osd_text_validate("a\x7F", out, sizeof(out)) == -1);
    CHECK(video_osd_text_validate(NULL, out, sizeof(out)) == -1);
    CHECK(video_osd_text_validate("x", NULL, 4) == -1);
    CHECK(video_osd_text_validate("x", out, 0) == -1);
    CHECK(video_osd_text_validate("abcd", small, sizeof(small)) == -1);
    CHECK(strcmp(out, "old") == 0);

    /* Exactly 32 characters pass (two-byte ones too); 33 are rejected. */
    text[0] = '\0';
    for (i = 0; i < VIDEO_OSD_TEXT_MAX_CHARS; i++) strcat(text, "\xC3\xA7");
    CHECK(video_osd_text_validate(text, out, sizeof(out)) == 0);
    CHECK(strlen(out) == 2 * VIDEO_OSD_TEXT_MAX_CHARS);
    strcat(text, "x");
    CHECK(video_osd_text_validate(text, out, sizeof(out)) == -1);
}

static void test_glyphs_and_render(void) {
    video_osd_bitmap_t bitmap;
    const unsigned char* question = video_osd_glyph('?');
    char text[40];

    CHECK(video_osd_glyph(0x1F514) == question);   /* unknown -> '?' */
    CHECK(video_osd_glyph(0x0A) == question);      /* control -> '?' */
    CHECK(video_osd_glyph(0xFFFD) == question);
    CHECK(video_osd_glyph(0x7F) == question);
    CHECK(video_osd_glyph(0xE2) != question);      /* a-circumflex */
    CHECK(video_osd_glyph(0x2026) != question);    /* ellipsis */
    CHECK(video_osd_glyph('A') != video_osd_glyph(0xC0));

    CHECK(video_osd_render("", &bitmap) == -1);
    CHECK(video_osd_render(NULL, &bitmap) == -1);
    CHECK(video_osd_render("x", NULL) == -1);

    CHECK(video_osd_render(VIDEO_OSD_TEXT_IDLE_DEFAULT, &bitmap) == 0);
    /* 7 chars * 16 + 16 = 128 */
    CHECK(bitmap.width == 128);
    CHECK(bitmap.height == VIDEO_OSD_HEIGHT);
    CHECK(bitmap.pitch == 128 * 4);
    CHECK(bitmap.width % 32 == 0);
    /* Corner is the semi-opaque black band. */
    CHECK(bitmap.pixels[0] == 0 && bitmap.pixels[3] == 0xC0);
    /* 'N' top-left pixel (row 0, bit 0 set: 0x63) is white and opaque. */
    {
        const uint8_t* px = bitmap.pixels + (size_t)VIDEO_OSD_PAD_Y * bitmap.pitch +
                            (size_t)VIDEO_OSD_PAD_X * 4U;
        CHECK(px[0] == 0xFF && px[1] == 0xFF && px[2] == 0xFF && px[3] == 0xFF);
    }
    video_osd_bitmap_free(&bitmap);
    CHECK(bitmap.pixels == NULL);
    video_osd_bitmap_free(NULL);

    CHECK(video_osd_render("Connecting camera\xE2\x80\xA6", &bitmap) == 0);
    CHECK(bitmap.width == 320);   /* 18 * 16 + 16 = 304 -> 320 */
    video_osd_bitmap_free(&bitmap);

    memset(text, 'W', 39);
    text[39] = '\0';
    CHECK(video_osd_render(text, &bitmap) == 0);
    CHECK(bitmap.width == VIDEO_OSD_MAX_WIDTH);   /* truncated to 32 chars */
    video_osd_bitmap_free(&bitmap);
}

static void test_driver_flow(void) {
    video_osd_driver_t driver;
    stub_t stub;
    int idle_pixels;

    /* Without a shared page nothing happens. */
    video_osd_teardown();
    video_osd_configure(1, 3000);
    video_osd_set_text(VIDEO_OSD_OVERLAY_IDLE, "x");
    video_osd_notify_line(1);
    video_osd_notify_source_changed();
    CHECK(video_osd_backend_failed() == 0);
    driver_with_stub(&driver, &stub);
    video_osd_driver_tick(&driver, 0);
    CHECK(stub.opens == 0);
    video_osd_driver_tick(NULL, 0);
    video_osd_driver_init(NULL, NULL);

    /* Disabled (default): the hardware is never touched. */
    fresh(0, 3000);
    driver_with_stub(&driver, &stub);
    video_osd_driver_tick(&driver, 100);
    video_osd_notify_line_at(1, 200);
    video_osd_driver_tick(&driver, 300);
    CHECK(stub.opens == 0 && stub.shows == 0 && stub.hides == 0);
    video_osd_driver_stop(&driver);
    CHECK(stub.closes == 0);

    /* Enabled, line closed: idle band. */
    fresh(1, 3000);
    driver_with_stub(&driver, &stub);
    video_osd_driver_tick(&driver, 1000);
    CHECK(stub.opens == 1 && stub.shows == 1);
    CHECK(driver.shown == VIDEO_OSD_OVERLAY_IDLE);
    CHECK(stub.last_width == 128);
    idle_pixels = stub.last_text_pixels;
    CHECK(idle_pixels > 0);
    video_osd_driver_tick(&driver, 1040);   /* steady state: no work */
    CHECK(stub.shows == 1);

    /* Line opens (any owner): connecting band, then clean video. */
    video_osd_notify_line_at(1, 2000);
    video_osd_driver_tick(&driver, 2000);
    CHECK(driver.shown == VIDEO_OSD_OVERLAY_CONNECTING && stub.shows == 2);
    CHECK(stub.last_width == 320);
    video_osd_notify_line_at(1, 3500);      /* repeated open keeps the deadline */
    video_osd_driver_tick(&driver, 4999);
    CHECK(driver.shown == VIDEO_OSD_OVERLAY_CONNECTING);
    video_osd_driver_tick(&driver, 5000);
    CHECK(driver.shown == VIDEO_OSD_OVERLAY_NONE && stub.hides == 1);
    video_osd_driver_tick(&driver, 5040);
    CHECK(stub.hides == 1);

    /* Source switch while open (hall camera): connecting again. */
    video_osd_notify_source_changed_at(6000);
    video_osd_driver_tick(&driver, 6000);
    CHECK(driver.shown == VIDEO_OSD_OVERLAY_CONNECTING && stub.shows == 3);
    video_osd_driver_tick(&driver, 9000);
    CHECK(driver.shown == VIDEO_OSD_OVERLAY_NONE);

    /* Line closes: idle band again. */
    video_osd_notify_line_at(0, 10000);
    video_osd_notify_line_at(0, 10001);
    video_osd_notify_source_changed_at(10002); /* closed: ignored */
    video_osd_driver_tick(&driver, 10003);
    CHECK(driver.shown == VIDEO_OSD_OVERLAY_IDLE && stub.shows == 4);

    /* Text change re-renders once; an identical text does not. */
    video_osd_set_text(VIDEO_OSD_OVERLAY_IDLE, "Sem chamada");
    video_osd_driver_tick(&driver, 10100);
    CHECK(stub.shows == 5 && stub.last_width == 192);
    video_osd_set_text(VIDEO_OSD_OVERLAY_IDLE, "Sem chamada");
    video_osd_driver_tick(&driver, 10200);
    CHECK(stub.shows == 5);
    video_osd_set_text(VIDEO_OSD_OVERLAY_CONNECTING, "A ligar c\xC3\xA2mara\xE2\x80\xA6");
    video_osd_set_text(VIDEO_OSD_OVERLAY_NONE, "ignored");
    video_osd_set_text(VIDEO_OSD_OVERLAY_IDLE, NULL);   /* empty: band hidden */
    video_osd_driver_tick(&driver, 10300);
    CHECK(stub.hides == 3 && stub.shows == 5);

    /* Connecting with a Portuguese text. */
    video_osd_notify_line_at(1, 11000);
    video_osd_driver_tick(&driver, 11000);
    CHECK(stub.shows == 6 && stub.last_width == 256);   /* 15*16+16 = 256 */

    /* Disabling hides; stop releases the backend. */
    video_osd_configure(0, 3000);
    video_osd_driver_tick(&driver, 11100);
    CHECK(driver.shown == VIDEO_OSD_OVERLAY_NONE);
    video_osd_driver_stop(&driver);
    CHECK(stub.closes == 1);
    video_osd_driver_stop(&driver);
    video_osd_driver_stop(NULL);
    CHECK(video_osd_backend_failed() == 0);
}

static void test_driver_leftover_area(void) {
    video_osd_driver_t first;
    video_osd_driver_t second;
    stub_t a;
    stub_t b;

    /* A worker killed while showing leaves the area enabled: the next
     * worker clears it even though the overlay is now disabled. */
    fresh(1, 3000);
    driver_with_stub(&first, &a);
    video_osd_driver_tick(&first, 100);
    CHECK(a.shows == 1);
    video_osd_configure(0, 3000);
    driver_with_stub(&second, &b);
    video_osd_driver_tick(&second, 200);
    CHECK(b.opens == 1 && b.hides == 1);
    video_osd_driver_tick(&second, 300);
    CHECK(b.hides == 1);
    video_osd_driver_stop(&second);

    /* Connecting time 0: hidden right after the line opens. */
    fresh(1, 0);
    driver_with_stub(&first, &a);
    video_osd_notify_line(1);
    video_osd_driver_tick(&first, video_osd_now_ms());
    CHECK(a.opens == 0 && a.shows == 0);
}

static void test_driver_failures(void) {
    video_osd_driver_t driver;
    video_osd_driver_t next;
    stub_t stub;
    stub_t next_stub;
    video_osd_backend_t empty;

    /* open failure disables the overlay for the run, including later workers */
    fresh(1, 3000);
    driver_with_stub(&driver, &stub);
    stub.fail_open = 1;
    video_osd_driver_tick(&driver, 100);
    CHECK(driver.failed == 1 && video_osd_backend_failed() == 1);
    video_osd_driver_tick(&driver, 200);
    CHECK(stub.opens == 1);
    driver_with_stub(&next, &next_stub);
    video_osd_driver_tick(&next, 300);
    CHECK(next.failed == 1 && next_stub.opens == 0);

    /* show failure closes the backend */
    fresh(1, 3000);
    driver_with_stub(&driver, &stub);
    stub.fail_show = 1;
    video_osd_driver_tick(&driver, 100);
    CHECK(driver.failed == 1 && stub.closes == 1);

    /* hide failure (line open past the connecting time) */
    fresh(1, 1000);
    driver_with_stub(&driver, &stub);
    video_osd_driver_tick(&driver, 100);
    video_osd_notify_line_at(1, 200);
    stub.fail_hide = 1;
    video_osd_driver_tick(&driver, 5000);
    CHECK(driver.failed == 1 && video_osd_backend_failed() == 1);

    /* hide failure on an empty text */
    fresh(1, 3000);
    video_osd_set_text(VIDEO_OSD_OVERLAY_IDLE, "");
    driver_with_stub(&driver, &stub);
    stub.fail_hide = 1;
    video_osd_driver_tick(&driver, 100);
    CHECK(driver.failed == 1);

    /* a backend without callbacks fails safely */
    fresh(1, 3000);
    memset(&empty, 0, sizeof(empty));
    video_osd_driver_init(&driver, &empty);
    video_osd_driver_tick(&driver, 100);
    CHECK(driver.failed == 1);
    video_osd_driver_init(&driver, NULL);
    CHECK(driver.failed == 0);

    video_osd_teardown();
    video_osd_teardown();
}

int main(void) {
    test_state_machine();
    test_utf8();
    test_normalize();
    test_validate();
    test_glyphs_and_render();
    test_driver_flow();
    test_driver_leftover_area();
    test_driver_failures();
    if (failures) {
        fprintf(stderr, "video_osd_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("video_osd_test: OK\n");
    return 0;
}

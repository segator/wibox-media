#include "keyframe_request.h"

#include <string.h>

#define RTCP_PT_PSFB 206
#define RTCP_PSFB_PLI 1
#define RTCP_PSFB_FIR 4

int keyframe_request_rtcp(const unsigned char *packet, size_t len)
{
    size_t offset = 0;

    if (!packet) return 0;
    while (len - offset >= 4) {
        const unsigned char *header = packet + offset;
        size_t packet_len = (((size_t)header[2] << 8) | header[3]) * 4U + 4U;
        unsigned int fmt = header[0] & 0x1fU;

        if ((header[0] >> 6) != 2 || packet_len > len - offset) {
            return 0;
        }
        /* PSFB needs at least the sender and media-source SSRCs. */
        if (header[1] == RTCP_PT_PSFB && packet_len >= 12 &&
            (fmt == RTCP_PSFB_PLI || fmt == RTCP_PSFB_FIR)) {
            return 1;
        }
        offset += packet_len;
    }
    return 0;
}

static const char *find_bounded(const char *haystack, size_t len,
                                const char *needle)
{
    size_t needle_len = strlen(needle);
    size_t i;

    if (needle_len == 0 || len < needle_len) return NULL;
    for (i = 0; i + needle_len <= len; i++) {
        if (memcmp(haystack + i, needle, needle_len) == 0) {
            return haystack + i;
        }
    }
    return NULL;
}

int keyframe_request_sip_info(const char *body, size_t len)
{
    if (!body || len == 0) return 0;
    return find_bounded(body, len, "media_control") != NULL &&
           find_bounded(body, len, "picture_fast_update") != NULL;
}

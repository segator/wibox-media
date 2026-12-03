#include "keyframe_request.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "CHECK failed at %s:%d: %s\n", \
                __FILE__, __LINE__, #condition); \
        exit(1); \
    } \
} while (0)

static void test_rtcp(void)
{
    /* Receiver report (PT 201, no blocks) followed by PLI (PT 206 FMT 1). */
    const unsigned char rr_pli[] = {
        0x80, 201, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
        0x81, 206, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02
    };
    /* FIR (PT 206 FMT 4) with one FCI entry. */
    const unsigned char fir[] = {
        0x84, 206, 0x00, 0x04, 0, 0, 0, 1, 0, 0, 0, 0,
        0, 0, 0, 2, 1, 0, 0, 0
    };
    /* Generic NACK is transport feedback (PT 205), not a keyframe request. */
    const unsigned char nack[] = {
        0x81, 205, 0x00, 0x03, 0, 0, 0, 1, 0, 0, 0, 2, 0, 1, 0, 0
    };
    /* REMB-style application feedback (PT 206 FMT 15). */
    const unsigned char afb[] = {
        0x8f, 206, 0x00, 0x02, 0, 0, 0, 1, 0, 0, 0, 0
    };
    unsigned char bad[sizeof(rr_pli)];

    CHECK(keyframe_request_rtcp(rr_pli, sizeof(rr_pli)) == 1);
    CHECK(keyframe_request_rtcp(fir, sizeof(fir)) == 1);
    CHECK(keyframe_request_rtcp(nack, sizeof(nack)) == 0);
    CHECK(keyframe_request_rtcp(afb, sizeof(afb)) == 0);
    CHECK(keyframe_request_rtcp(NULL, 12) == 0);
    CHECK(keyframe_request_rtcp(rr_pli, 3) == 0);
    /* Truncated compound: PLI length exceeds the datagram. */
    CHECK(keyframe_request_rtcp(rr_pli, sizeof(rr_pli) - 1) == 0);
    /* Wrong RTP/RTCP version. */
    memcpy(bad, rr_pli, sizeof(bad));
    bad[0] = 0x40;
    CHECK(keyframe_request_rtcp(bad, sizeof(bad)) == 0);
    /* PLI without the media SSRC is malformed. */
    memcpy(bad, rr_pli, sizeof(bad));
    bad[8 + 3] = 0x01;
    CHECK(keyframe_request_rtcp(bad, 16) == 0);
}

static void test_sip_info(void)
{
    const char *xml =
        "<?xml version=\"1.0\" encoding=\"utf-8\" ?>\r\n"
        "<media_control><vc_primitive><to_encoder>"
        "<picture_fast_update/></to_encoder></vc_primitive></media_control>\r\n";
    const char *dtmf = "Signal=#\r\nDuration=160\r\n";

    CHECK(keyframe_request_sip_info(xml, strlen(xml)) == 1);
    CHECK(keyframe_request_sip_info(dtmf, strlen(dtmf)) == 0);
    CHECK(keyframe_request_sip_info("picture_fast_update", 19) == 0);
    CHECK(keyframe_request_sip_info(xml, 20) == 0);
    CHECK(keyframe_request_sip_info(NULL, 10) == 0);
    CHECK(keyframe_request_sip_info(xml, 0) == 0);
}

int main(void)
{
    test_rtcp();
    test_sip_info();
    puts("RESULT keyframe_request PASS");
    return 0;
}

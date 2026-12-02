#ifndef WIBOX_KEYFRAME_REQUEST_H
#define WIBOX_KEYFRAME_REQUEST_H

#include <stddef.h>

/*
 * Returns 1 when a (compound) RTCP packet contains a payload-specific
 * feedback message asking for a new keyframe: PLI (PT 206, FMT 1) or
 * FIR (PT 206, FMT 4). Malformed packets return 0.
 */
int keyframe_request_rtcp(const unsigned char *packet, size_t len);

/*
 * Returns 1 when a SIP INFO body is an XML media-control request
 * (application/media_control+xml) containing picture_fast_update.
 */
int keyframe_request_sip_info(const char *body, size_t len);

#endif

#include "sip_calling.h"
#include "sip_sdp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>

#define THIS_FILE "sip_calling"

// Module state
static sip_call_config_t config;
static pjsip_endpoint* sip_endpt = NULL;
static pj_pool_t* pool = NULL;
static sip_call_session_t current_session;
static sip_call_state_callback_t state_callback = NULL;
static int incoming_calls_enabled = 1;
static sip_call_audio_callback_t audio_callback = NULL;
static void* callback_user_data = NULL;

// Forward declarations
static void set_call_state(sip_call_state_t new_state);
static pj_status_t send_invite_request(void);
static pj_status_t send_ack_request(pjsip_rx_data* rdata);
static pj_status_t send_bye_request(void);
static void clear_session_data(void);
static void store_dialog_info_from_invite(pjsip_rx_data *rdata);
static void store_dialog_info_from_response(pjsip_rx_data *rdata);

/*
 * current_session (and outgoing_invite_tdata) are touched by several threads:
 * the pjsip thread (incoming INVITE/ACK/BYE/CANCEL, responses), the serial
 * monitor thread and MQTT/DING threads (make_call, terminate_call, timeout).
 * A single recursive mutex, taken at every public entry point that reads or
 * mutates the session, serializes those operations so e.g. a terminate racing
 * an incoming 200 OK can no longer read a half-written / memset() buffer.
 * Recursive so the state-change callbacks (which re-enter sip_calling_get_*)
 * on the same thread do not self-deadlock.
 */
static pthread_mutex_t session_mutex;
static pthread_once_t session_mutex_once = PTHREAD_ONCE_INIT;
static void session_mutex_init(void) {
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&session_mutex, &attr);
    pthread_mutexattr_destroy(&attr);
}
static void session_lock(void) {
    pthread_once(&session_mutex_once, session_mutex_init);
    pthread_mutex_lock(&session_mutex);
}
static void session_unlock(void) {
    pthread_mutex_unlock(&session_mutex);
}

/* Locked internals (called with session_mutex held via the public wrappers). */
static pj_status_t sip_calling_make_call_locked(void);
static pj_status_t sip_calling_handle_incoming_invite_locked(pjsip_rx_data *rdata);
static pj_status_t sip_calling_handle_incoming_ack_locked(pjsip_rx_data *rdata);
static pj_status_t sip_calling_handle_incoming_bye_locked(pjsip_rx_data *rdata);
static pj_status_t sip_calling_handle_incoming_cancel_locked(pjsip_rx_data *rdata);
static pj_status_t sip_calling_terminate_call_locked(void);
static sip_call_state_t sip_calling_get_state_locked(void);
static pj_bool_t sip_calling_is_call_active_locked(void);
static const sip_call_session_t* sip_calling_get_session_locked(void);
static pj_bool_t sip_calling_check_timeout_locked(void);
static pj_bool_t sip_calling_handle_response_locked(pjsip_rx_data *rdata);

pj_status_t sip_calling_init(const sip_call_config_t* call_config,
                            pjsip_endpoint* endpt,
                            pj_pool_t* mem_pool) {
    if (!call_config || !endpt || !mem_pool) {
        return PJ_EINVAL;
    }

    // Store configuration
    memcpy(&config, call_config, sizeof(sip_call_config_t));
    sip_endpt = endpt;
    pool = mem_pool;
    incoming_calls_enabled = 1;

    // Initialize session
    memset(&current_session, 0, sizeof(sip_call_session_t));
    current_session.state = SIP_CALL_STATE_IDLE;
    current_session.direction = SIP_CALL_DIRECTION_NONE;
    current_session.remote_rtp_port = 8000;  // Default
    current_session.remote_dtmf_payload_type = 101;
    current_session.remote_video_rtp_port = 0;
    current_session.remote_video_payload_type = 0;

    PJ_LOG(3,(THIS_FILE, "Unified SIP calling initialized - target: %s, timeout: %ds",
              config.target_uri, config.call_timeout_seconds));

    return PJ_SUCCESS;
}

void sip_calling_set_callbacks(sip_call_state_callback_t state_cb,
                              sip_call_audio_callback_t audio_cb,
                              void* user_data) {
    state_callback = state_cb;
    audio_callback = audio_cb;
    callback_user_data = user_data;
}

void sip_calling_set_call_timeout(int timeout_seconds) {
    if (timeout_seconds < 10) timeout_seconds = 10;
    if (timeout_seconds > 120) timeout_seconds = 120;
    config.call_timeout_seconds = timeout_seconds;
    printf("sip_calling: outgoing call timeout set to %d seconds\n", config.call_timeout_seconds);
}

pj_status_t sip_calling_set_target_uri(const char* target_uri) {
    if (!target_uri || !target_uri[0]) {
        return PJ_EINVAL;
    }
    if (current_session.state != SIP_CALL_STATE_IDLE) {
        printf("sip_calling: target URI update rejected while call state=%d\n",
               current_session.state);
        return PJ_EBUSY;
    }

    strncpy(config.target_uri, target_uri, sizeof(config.target_uri) - 1);
    config.target_uri[sizeof(config.target_uri) - 1] = '\0';
    printf("sip_calling: outgoing call target set to %s\n", config.target_uri);
    return PJ_SUCCESS;
}

void sip_calling_set_video_config(int local_video_rtp_port, int video_payload_type) {
    config.local_video_rtp_port = local_video_rtp_port > 0 ? local_video_rtp_port : 0;
    if (video_payload_type > 0 && video_payload_type < 128) {
        config.video_payload_type = video_payload_type;
    }
    printf("sip_calling: video config set to port=%d payload=%d\n",
           config.local_video_rtp_port, config.video_payload_type);
}

void sip_calling_set_incoming_calls_enabled(int enabled) {
    incoming_calls_enabled = enabled ? 1 : 0;
    printf("sip_calling: incoming calls %s\n",
           incoming_calls_enabled ? "enabled" : "disabled");
}

static int tag_matches(const pj_str_t *request_tag, const pj_str_t *stored_tag) {
    if (stored_tag->slen <= 0) {
        return 1;  // Nothing learned yet (early outgoing dialog)
    }
    return request_tag && request_tag->slen > 0 &&
           pj_strcmp(request_tag, stored_tag) == 0;
}

static int call_id_matches(pjsip_rx_data *rdata) {
    pjsip_cid_hdr *cid_hdr;

    if (current_session.state == SIP_CALL_STATE_IDLE ||
        current_session.call_id.slen <= 0) {
        return 0;
    }
    cid_hdr = (pjsip_cid_hdr*)pjsip_msg_find_hdr(rdata->msg_info.msg,
                                                  PJSIP_H_CALL_ID, NULL);
    return cid_hdr && pj_strcmp(&cid_hdr->id, &current_session.call_id) == 0;
}

pj_bool_t sip_calling_request_in_dialog(pjsip_rx_data *rdata,
                                        pj_bool_t require_to_tag) {
    pjsip_from_hdr *from_hdr;
    pjsip_to_hdr *to_hdr;

    if (!rdata || !rdata->msg_info.msg || !call_id_matches(rdata)) {
        return PJ_FALSE;
    }

    // The peer's From tag is the remote tag we learned for this dialog.
    from_hdr = (pjsip_from_hdr*)pjsip_msg_find_hdr(rdata->msg_info.msg,
                                                    PJSIP_H_FROM, NULL);
    if (!tag_matches(from_hdr ? &from_hdr->tag : NULL,
                     &current_session.remote_tag)) {
        return PJ_FALSE;
    }

    // In-dialog requests carry our tag in To. CANCEL mirrors the original
    // INVITE and has no To tag, so callers can skip this check.
    if (require_to_tag) {
        to_hdr = (pjsip_to_hdr*)pjsip_msg_find_hdr(rdata->msg_info.msg,
                                                    PJSIP_H_TO, NULL);
        if (!tag_matches(to_hdr ? &to_hdr->tag : NULL,
                         &current_session.local_tag)) {
            return PJ_FALSE;
        }
    }
    return PJ_TRUE;
}

void sip_calling_set_local_ip(const char* local_ip) {
    if (!local_ip || !local_ip[0]) {
        return;
    }
    if (strcmp(config.local_ip, local_ip) == 0) {
        return;  // unchanged
    }
    PJ_LOG(3,(THIS_FILE, "sip_calling: local IP updated %s -> %s",
              config.local_ip[0] ? config.local_ip : "(unset)", local_ip));
    strncpy(config.local_ip, local_ip, sizeof(config.local_ip) - 1);
    config.local_ip[sizeof(config.local_ip) - 1] = '\0';
}

static void set_call_state(sip_call_state_t new_state) {
    sip_call_state_t old_state = current_session.state;

    if (old_state != new_state) {
        current_session.state = new_state;

        PJ_LOG(3,(THIS_FILE, "Call state changed: %d -> %d (direction: %d)",
                  old_state, new_state, current_session.direction));

        // Update timing
        if (new_state == SIP_CALL_STATE_CALLING) {
            current_session.call_start_time = time(NULL);
        } else if (new_state == SIP_CALL_STATE_IDLE) {
            // Clear all session data when going to idle
            clear_session_data();
        } else if (new_state == SIP_CALL_STATE_FAILED) {
            // Auto-reset to IDLE after brief delay for failed calls
            PJ_LOG(2,(THIS_FILE, "Call failed - resetting to IDLE"));
            clear_session_data();
            current_session.state = SIP_CALL_STATE_IDLE;  // Override the state change
            new_state = SIP_CALL_STATE_IDLE;  // Update for callback
        } else if (new_state == SIP_CALL_STATE_ESTABLISHED) {
            // Trigger audio callback when call is established
            if (audio_callback) {
                audio_callback(current_session.remote_ip,
                              current_session.remote_rtp_port,
                              current_session.remote_video_rtp_port,
                              callback_user_data);
            }
        }

        // Notify callback
        if (state_callback) {
            state_callback(old_state, new_state, callback_user_data);
        }
    }
}

static pjsip_tx_data *outgoing_invite_tdata = NULL;

static void release_outgoing_invite_tdata(void) {
    if (outgoing_invite_tdata) {
        pjsip_tx_data_dec_ref(outgoing_invite_tdata);
        outgoing_invite_tdata = NULL;
    }
}

static void clear_session_data(void) {
    release_outgoing_invite_tdata();
    current_session.call_start_time = 0;
    current_session.direction = SIP_CALL_DIRECTION_NONE;
    current_session.remote_rtp_port = 8000;
    current_session.remote_dtmf_payload_type = 101;
    current_session.remote_video_rtp_port = 0;
    current_session.remote_video_payload_type = 0;
    current_session.invite_cseq = 0;

    // Clear all string data
    memset(current_session.call_id_buf, 0, sizeof(current_session.call_id_buf));
    memset(current_session.local_tag_buf, 0, sizeof(current_session.local_tag_buf));
    memset(current_session.remote_tag_buf, 0, sizeof(current_session.remote_tag_buf));
    memset(current_session.remote_contact_buf, 0, sizeof(current_session.remote_contact_buf));
    memset(current_session.remote_uri_buf, 0, sizeof(current_session.remote_uri_buf));
    memset(current_session.remote_ip, 0, sizeof(current_session.remote_ip));

    // Reset pj_str_t references
    current_session.call_id.slen = 0;
    current_session.local_tag.slen = 0;
    current_session.remote_tag.slen = 0;
    current_session.remote_contact.slen = 0;
    current_session.remote_uri.slen = 0;
}

static pj_status_t sip_calling_make_call_locked(void) {
    if (current_session.state != SIP_CALL_STATE_IDLE) {
        PJ_LOG(2,(THIS_FILE, "Cannot make call - already in state %d", current_session.state));
        return PJ_EBUSY;
    }

    PJ_LOG(3,(THIS_FILE, "Initiating outgoing call to %s", config.target_uri));

    current_session.direction = SIP_CALL_DIRECTION_OUTGOING;
    set_call_state(SIP_CALL_STATE_CALLING);

    return send_invite_request();
}

static void store_dialog_info_from_invite(pjsip_rx_data *rdata) {
    // Store Call-ID
    pjsip_cid_hdr *cid_hdr = (pjsip_cid_hdr*)
        pjsip_msg_find_hdr(rdata->msg_info.msg, PJSIP_H_CALL_ID, NULL);
    if (cid_hdr) {
        size_t source_len = cid_hdr->id.slen > 0 ? (size_t)cid_hdr->id.slen : 0;
        size_t len = source_len < sizeof(current_session.call_id_buf) - 1 ?
                     source_len : sizeof(current_session.call_id_buf) - 1;
        memcpy(current_session.call_id_buf, cid_hdr->id.ptr, len);
        current_session.call_id_buf[len] = '\0';
        current_session.call_id.ptr = current_session.call_id_buf;
        current_session.call_id.slen = len;
        PJ_LOG(3,(THIS_FILE, "Stored Call-ID: %.*s", current_session.call_id.slen, current_session.call_id.ptr));
    }

    // Store remote tag from From header (their tag)
    pjsip_from_hdr *from_hdr = (pjsip_from_hdr*)
        pjsip_msg_find_hdr(rdata->msg_info.msg, PJSIP_H_FROM, NULL);
    if (from_hdr) {
        if (from_hdr->tag.slen > 0) {
            size_t source_len = (size_t)from_hdr->tag.slen;
            size_t len = source_len < sizeof(current_session.remote_tag_buf) - 1 ?
                         source_len : sizeof(current_session.remote_tag_buf) - 1;
            memcpy(current_session.remote_tag_buf, from_hdr->tag.ptr, len);
            current_session.remote_tag_buf[len] = '\0';
            current_session.remote_tag.ptr = current_session.remote_tag_buf;
            current_session.remote_tag.slen = len;
            PJ_LOG(3,(THIS_FILE, "Stored remote tag: %.*s", current_session.remote_tag.slen, current_session.remote_tag.ptr));
        }

        // Store remote URI from From header
        char uri_buf[128];
        int uri_len = pjsip_uri_print(PJSIP_URI_IN_FROMTO_HDR, from_hdr->uri, uri_buf, sizeof(uri_buf));
        if (uri_len > 0) {
            uri_buf[uri_len] = '\0';
            size_t source_len = (size_t)uri_len;
            size_t len = source_len < sizeof(current_session.remote_uri_buf) - 1 ?
                         source_len : sizeof(current_session.remote_uri_buf) - 1;
            memcpy(current_session.remote_uri_buf, uri_buf, len);
            current_session.remote_uri_buf[len] = '\0';
            current_session.remote_uri.ptr = current_session.remote_uri_buf;
            current_session.remote_uri.slen = len;
            PJ_LOG(3,(THIS_FILE, "Stored remote URI: %.*s", current_session.remote_uri.slen, current_session.remote_uri.ptr));
        }
    }

    // Store remote contact for routing
    pjsip_contact_hdr *contact_hdr = (pjsip_contact_hdr*)
        pjsip_msg_find_hdr(rdata->msg_info.msg, PJSIP_H_CONTACT, NULL);
    if (contact_hdr && contact_hdr->uri) {
        char contact_buf[128];
        int contact_len = pjsip_uri_print(PJSIP_URI_IN_CONTACT_HDR, contact_hdr->uri, contact_buf, sizeof(contact_buf));
        if (contact_len > 0) {
            contact_buf[contact_len] = '\0';
            size_t source_len = (size_t)contact_len;
            size_t len = source_len < sizeof(current_session.remote_contact_buf) - 1 ?
                         source_len : sizeof(current_session.remote_contact_buf) - 1;
            memcpy(current_session.remote_contact_buf, contact_buf, len);
            current_session.remote_contact_buf[len] = '\0';
            current_session.remote_contact.ptr = current_session.remote_contact_buf;
            current_session.remote_contact.slen = len;
            PJ_LOG(3,(THIS_FILE, "Stored remote contact: %.*s", current_session.remote_contact.slen, current_session.remote_contact.ptr));
        }
    }

    // Extract remote IP for RTP
    strcpy(current_session.remote_ip, pj_inet_ntoa(rdata->pkt_info.src_addr.ipv4.sin_addr));
}

static void store_dialog_info_from_response(pjsip_rx_data *rdata) {
    // Store remote tag from To header (their tag)
    pjsip_to_hdr *to_hdr = (pjsip_to_hdr*)
        pjsip_msg_find_hdr(rdata->msg_info.msg, PJSIP_H_TO, NULL);
    if (to_hdr && to_hdr->tag.slen > 0) {
        size_t source_len = (size_t)to_hdr->tag.slen;
        size_t len = source_len < sizeof(current_session.remote_tag_buf) - 1 ?
                     source_len : sizeof(current_session.remote_tag_buf) - 1;
        memcpy(current_session.remote_tag_buf, to_hdr->tag.ptr, len);
        current_session.remote_tag_buf[len] = '\0';
        current_session.remote_tag.ptr = current_session.remote_tag_buf;
        current_session.remote_tag.slen = len;
        PJ_LOG(3,(THIS_FILE, "Stored remote tag from response: %.*s", current_session.remote_tag.slen, current_session.remote_tag.ptr));
    }

    // Store remote contact for BYE routing
    pjsip_contact_hdr *contact_hdr = (pjsip_contact_hdr*)
        pjsip_msg_find_hdr(rdata->msg_info.msg, PJSIP_H_CONTACT, NULL);
    if (contact_hdr && contact_hdr->uri) {
        char contact_buf[128];
        int len = pjsip_uri_print(PJSIP_URI_IN_CONTACT_HDR, contact_hdr->uri, contact_buf, sizeof(contact_buf));
        if (len > 0) {
            contact_buf[len] = '\0';
            size_t source_len = (size_t)len;
            size_t buf_len = source_len < sizeof(current_session.remote_contact_buf) - 1 ?
                             source_len : sizeof(current_session.remote_contact_buf) - 1;
            memcpy(current_session.remote_contact_buf, contact_buf, buf_len);
            current_session.remote_contact_buf[buf_len] = '\0';
            current_session.remote_contact.ptr = current_session.remote_contact_buf;
            current_session.remote_contact.slen = buf_len;
        }
    }

    // Extract remote IP for RTP
    strcpy(current_session.remote_ip, pj_inet_ntoa(rdata->pkt_info.src_addr.ipv4.sin_addr));
}

static pj_status_t send_cancel_request(void) {
    pjsip_tx_data *tdata;
    pj_status_t status;

    if (current_session.direction != SIP_CALL_DIRECTION_OUTGOING ||
        !outgoing_invite_tdata) {
        PJ_LOG(2,(THIS_FILE, "Cannot send CANCEL: original outgoing INVITE is unavailable"));
        return PJ_EINVAL;
    }

    status = pjsip_endpt_create_cancel(sip_endpt, outgoing_invite_tdata, &tdata);
    if (status != PJ_SUCCESS) {
        PJ_LOG(1,(THIS_FILE, "Failed to create CANCEL request: %d", status));
        return status;
    }

    status = pjsip_endpt_send_request_stateless(sip_endpt, tdata, NULL, NULL);
    if (status == PJ_SUCCESS) {
        PJ_LOG(3,(THIS_FILE, "CANCEL request sent for outgoing INVITE"));
    } else {
        PJ_LOG(1,(THIS_FILE, "Failed to send CANCEL request: %d", status));
    }

    return status;
}

static pj_status_t sip_calling_handle_incoming_invite_locked(pjsip_rx_data *rdata) {
    pjsip_tx_data *tdata;
    pj_status_t status;
    pj_str_t sdp_str;
    pjsip_msg_body *body;
    int remote_rtp_port = 8000;
    int remote_dtmf_payload_type = 101;
    int remote_video_rtp_port = 0;
    int remote_video_payload_type = 0;
    char local_tag_buf[32];

    PJ_LOG(3,(THIS_FILE, "=== HANDLING INCOMING INVITE ==="));

    // Check if we're already in a call
    if (current_session.state != SIP_CALL_STATE_IDLE) {
        // Check if this is a re-INVITE for an existing call
        if (call_id_matches(rdata) &&
            !sip_calling_request_in_dialog(rdata, PJ_TRUE)) {
            PJ_LOG(2,(THIS_FILE, "re-INVITE Call-ID matches but dialog tags do not - rejecting"));
            pjsip_endpt_respond_stateless(sip_endpt, rdata, 481, NULL, NULL, NULL);
            return PJ_EBUSY;
        }
        if (sip_calling_request_in_dialog(rdata, PJ_TRUE)) {
            PJ_LOG(3,(THIS_FILE, "Received re-INVITE for established call"));

            // Create proper 200 OK response with SDP for re-INVITE
            status = pjsip_endpt_create_response(sip_endpt, rdata, 200, NULL, &tdata);
            if (status == PJ_SUCCESS) {
                // Add SDP body (reuse SDP creation logic)
                status = sip_calling_create_sdp_offer(tdata->pool, config.local_ip,
                                                     config.local_rtp_port,
                                                     config.local_video_rtp_port,
                                                     current_session.remote_video_payload_type ?
                                                     current_session.remote_video_payload_type :
                                                     config.video_payload_type,
                                                     &sdp_str);
                if (status == PJ_SUCCESS) {
                    pj_str_t content_type = pj_str("application");
                    pj_str_t content_subtype = pj_str("sdp");
                    body = pjsip_msg_body_create(tdata->pool, &content_type, &content_subtype, &sdp_str);
                    tdata->msg->body = body;
                }
                pjsip_endpt_send_response2(sip_endpt, rdata, tdata, NULL, NULL);
            } else {
                pjsip_endpt_respond_stateless(sip_endpt, rdata, 200, NULL, NULL, NULL);
            }
            return PJ_SUCCESS;
        } else if (!incoming_calls_enabled) {
            PJ_LOG(2,(THIS_FILE, "Incoming call declined - incoming calls are disabled"));
            pjsip_endpt_respond_stateless(sip_endpt, rdata, 603, NULL, NULL, NULL);
            return PJ_EBUSY;
        } else {
            // Different call - check if we should prioritize incoming call
            if (current_session.state == SIP_CALL_STATE_CALLING ||
                current_session.state == SIP_CALL_STATE_RINGING) {
                // Outgoing call not yet answered - prioritize incoming call
                PJ_LOG(3,(THIS_FILE, "Incoming call received while outgoing call in progress (state %d) - prioritizing incoming call", current_session.state));

                // Send CANCEL to terminate outgoing call if in CALLING/RINGING state
                if (current_session.direction == SIP_CALL_DIRECTION_OUTGOING) {
                    PJ_LOG(3,(THIS_FILE, "Terminating outgoing call to accept incoming call"));
                    send_cancel_request();
                }

                // Reset session for incoming call
                set_call_state(SIP_CALL_STATE_IDLE);
                // Fall through to handle incoming call normally
            } else {
                // Call is established or in other states - reject incoming call
                PJ_LOG(2,(THIS_FILE, "Incoming call rejected - already in established call (state %d)", current_session.state));
                pjsip_endpt_respond_stateless(sip_endpt, rdata, 486, NULL, NULL, NULL); // Busy Here
                return PJ_EBUSY;
            }
        }
    }

    if (!incoming_calls_enabled) {
        PJ_LOG(2,(THIS_FILE, "Incoming call declined - incoming calls are disabled"));
        pjsip_endpt_respond_stateless(sip_endpt, rdata, 603, NULL, NULL, NULL);
        return PJ_EBUSY;
    }

    // Set up for incoming call (same logic as before)
    current_session.direction = SIP_CALL_DIRECTION_INCOMING;

    // ... rest of the function remains the same
    // Store dialog information from the INVITE
    store_dialog_info_from_invite(rdata);

    // Parse incoming SDP to get remote RTP port
    if (rdata->msg_info.msg->body && rdata->msg_info.msg->body->data) {
        PJ_LOG(3,(THIS_FILE, "SDP body found, length: %d", rdata->msg_info.msg->body->len));
        char *sdp_content = (char*)rdata->msg_info.msg->body->data;
        PJ_LOG(3,(THIS_FILE, "Remote SDP:\n%.*s",
                  (int)rdata->msg_info.msg->body->len, sdp_content));
        sip_calling_parse_sdp_answer(sdp_content, &remote_rtp_port,
                                     &remote_dtmf_payload_type,
                                     &remote_video_rtp_port,
                                     &remote_video_payload_type);
        current_session.remote_rtp_port = remote_rtp_port;
        current_session.remote_dtmf_payload_type = remote_dtmf_payload_type;
        current_session.remote_video_rtp_port = remote_video_rtp_port;
        current_session.remote_video_payload_type = remote_video_payload_type;
        PJ_LOG(3,(THIS_FILE, "Parsed remote RTP: audio=%d dtmf_payload=%d video=%d h264_payload=%d",
                  remote_rtp_port, remote_dtmf_payload_type,
                  remote_video_rtp_port, remote_video_payload_type));
    }

    // Generate our local tag
    snprintf(local_tag_buf, sizeof(local_tag_buf), "wibox-%ld", time(NULL));
    strcpy(current_session.local_tag_buf, local_tag_buf);
    current_session.local_tag.ptr = current_session.local_tag_buf;
    current_session.local_tag.slen = strlen(local_tag_buf);

    // Create 200 OK response
    status = pjsip_endpt_create_response(sip_endpt, rdata, 200, NULL, &tdata);
    if (status != PJ_SUCCESS) {
        PJ_LOG(1,(THIS_FILE, "Failed to create 200 OK response: %d", status));
        set_call_state(SIP_CALL_STATE_FAILED);
        return status;
    }

    // Set our To tag in the response
    pjsip_to_hdr *resp_to_hdr = (pjsip_to_hdr*)
        pjsip_msg_find_hdr(tdata->msg, PJSIP_H_TO, NULL);
    if (resp_to_hdr) {
        pj_str_t to_tag_str = pj_str(local_tag_buf);
        pj_strdup(tdata->pool, &resp_to_hdr->tag, &to_tag_str);
    }

    // Add Contact header
    pjsip_contact_hdr *contact_hdr;
    pj_str_t contact_uri;
    char contact_str[64];
    snprintf(contact_str, sizeof(contact_str), "<sip:wibox@%s:%d>",
             config.local_ip, config.local_sip_port);
    pj_strdup2(tdata->pool, &contact_uri, contact_str);
    contact_hdr = pjsip_contact_hdr_create(tdata->pool);
    contact_hdr->uri = pjsip_parse_uri(tdata->pool, contact_uri.ptr, contact_uri.slen, 0);
    pjsip_msg_add_hdr(tdata->msg, (pjsip_hdr*)contact_hdr);

    // Create and add SDP answer
    status = sip_calling_create_sdp_offer(tdata->pool, config.local_ip,
                                         config.local_rtp_port,
                                         config.local_video_rtp_port,
                                         current_session.remote_video_payload_type ?
                                         current_session.remote_video_payload_type :
                                         config.video_payload_type,
                                         &sdp_str);
    if (status != PJ_SUCCESS) {
        PJ_LOG(1,(THIS_FILE, "Failed to create SDP answer: %d", status));
        set_call_state(SIP_CALL_STATE_FAILED);
        return status;
    }

    // Add SDP body
    pj_str_t content_type = pj_str("application");
    pj_str_t content_subtype = pj_str("sdp");
    body = pjsip_msg_body_create(tdata->pool, &content_type, &content_subtype, &sdp_str);
    tdata->msg->body = body;

    // Add Content-Type header
    pjsip_generic_string_hdr *ct_hdr;
    pj_str_t ct_name = pj_str("Content-Type");
    pj_str_t ct_value = pj_str("application/sdp");
    ct_hdr = pjsip_generic_string_hdr_create(tdata->pool, &ct_name, &ct_value);
    pjsip_msg_add_hdr(tdata->msg, (pjsip_hdr*)ct_hdr);

    // Send 200 OK response
    status = pjsip_endpt_send_response2(sip_endpt, rdata, tdata, NULL, NULL);
    if (status != PJ_SUCCESS) {
        PJ_LOG(1,(THIS_FILE, "Failed to send 200 OK response: %d", status));
        set_call_state(SIP_CALL_STATE_FAILED);
        return status;
    }

    PJ_LOG(3,(THIS_FILE, "200 OK response sent for incoming call"));

    // Move to INCOMING state (waiting for ACK)
    set_call_state(SIP_CALL_STATE_INCOMING);

    return PJ_SUCCESS;
}

static pj_status_t sip_calling_handle_incoming_ack_locked(pjsip_rx_data *rdata) {
    PJ_LOG(3,(THIS_FILE, "Received ACK for incoming call"));

    // Verify this ACK belongs to our current dialog (Call-ID and tags)
    if (!sip_calling_request_in_dialog(rdata, PJ_TRUE)) {
        PJ_LOG(2,(THIS_FILE, "ACK doesn't match current dialog"));
        return PJ_EINVAL;
    }

    if (current_session.state != SIP_CALL_STATE_INCOMING) {
        PJ_LOG(2,(THIS_FILE, "Received ACK but not in INCOMING state (state: %d)", current_session.state));
        return PJ_EINVAL;
    }

    // Call is now established
    set_call_state(SIP_CALL_STATE_ESTABLISHED);

    return PJ_SUCCESS;
}

static pj_status_t sip_calling_handle_incoming_bye_locked(pjsip_rx_data *rdata) {
    PJ_LOG(3,(THIS_FILE, "Received BYE request"));

    // Verify this BYE belongs to our current dialog (Call-ID and tags)
    if (!sip_calling_request_in_dialog(rdata, PJ_TRUE)) {
        PJ_LOG(2,(THIS_FILE, "BYE doesn't match current dialog"));
        pjsip_endpt_respond_stateless(sip_endpt, rdata, 481, NULL, NULL, NULL); // Call/Transaction Does Not Exist
        return PJ_EINVAL;
    }

    // Send 200 OK response to BYE
    pjsip_endpt_respond_stateless(sip_endpt, rdata, 200, NULL, NULL, NULL);

    // Terminate the call
    set_call_state(SIP_CALL_STATE_IDLE);

    return PJ_SUCCESS;
}

static pj_status_t sip_calling_handle_incoming_cancel_locked(pjsip_rx_data *rdata) {
    PJ_LOG(3,(THIS_FILE, "Received CANCEL request"));

    // CANCEL mirrors the INVITE: match Call-ID and From tag, no To tag.
    if (!sip_calling_request_in_dialog(rdata, PJ_FALSE)) {
        PJ_LOG(2,(THIS_FILE, "CANCEL doesn't match current dialog"));
        pjsip_endpt_respond_stateless(sip_endpt, rdata, 481, NULL, NULL, NULL);
        return PJ_EINVAL;
    }

    // Send 200 OK response to CANCEL
    pjsip_endpt_respond_stateless(sip_endpt, rdata, 200, NULL, NULL, NULL);

    // Terminate the call if it's in INCOMING state
    if (current_session.state == SIP_CALL_STATE_INCOMING) {
        set_call_state(SIP_CALL_STATE_IDLE);
    }

    return PJ_SUCCESS;
}

static pj_status_t send_invite_request(void) {
    pjsip_tx_data *tdata;
    pj_status_t status;
    pj_str_t target_uri_str;
    pj_str_t from_uri_str;
    pj_str_t sdp_str;
    pjsip_msg_body *body;
    char from_uri_buf[128];
    char call_id_buf[64];

    // Create URI strings
    target_uri_str = pj_str(config.target_uri);

    snprintf(from_uri_buf, sizeof(from_uri_buf), "sip:caller@%s:%d",
             config.local_ip, config.local_sip_port);
    from_uri_str = pj_str(from_uri_buf);

    // Generate Call-ID
    snprintf(call_id_buf, sizeof(call_id_buf), "call-%ld@%s",
             time(NULL), config.local_ip);
    pj_str_t call_id_str = pj_str(call_id_buf);

    // Store Call-ID
    strcpy(current_session.call_id_buf, call_id_buf);
    current_session.call_id = pj_str(current_session.call_id_buf);

    // Create INVITE request
    status = pjsip_endpt_create_request(sip_endpt, pjsip_get_invite_method(),
                                       &target_uri_str, &from_uri_str, &target_uri_str,
                                       NULL, &call_id_str, -1, NULL, &tdata);

    if (status != PJ_SUCCESS) {
        PJ_LOG(1,(THIS_FILE, "Failed to create INVITE request: %d", status));
        set_call_state(SIP_CALL_STATE_FAILED);
        return status;
    }

    // Capture the CSeq that PJSIP generated for the INVITE
    pjsip_cseq_hdr *cseq_hdr = (pjsip_cseq_hdr*)
        pjsip_msg_find_hdr(tdata->msg, PJSIP_H_CSEQ, NULL);
    if (cseq_hdr) {
        current_session.invite_cseq = cseq_hdr->cseq;
        PJ_LOG(3,(THIS_FILE, "INVITE CSeq: %d", current_session.invite_cseq));
    }

    // Generate and set our local tag (From tag for outgoing call)
    char local_tag_buf[32];
    snprintf(local_tag_buf, sizeof(local_tag_buf), "caller-%ld", time(NULL));

    pjsip_from_hdr *from_hdr = (pjsip_from_hdr*)
        pjsip_msg_find_hdr(tdata->msg, PJSIP_H_FROM, NULL);
    if (from_hdr) {
        pj_str_t from_tag_str = pj_str(local_tag_buf);
        pj_strdup(tdata->pool, &from_hdr->tag, &from_tag_str);

        // Store our local tag
        strcpy(current_session.local_tag_buf, local_tag_buf);
        current_session.local_tag = pj_str(current_session.local_tag_buf);
    }

    // Add Contact header
    pjsip_contact_hdr *contact_hdr;
    pj_str_t contact_uri;
    char contact_str[128];
    snprintf(contact_str, sizeof(contact_str), "<sip:caller@%s:%d>",
             config.local_ip, config.local_sip_port);
    pj_strdup2(tdata->pool, &contact_uri, contact_str);
    contact_hdr = pjsip_contact_hdr_create(tdata->pool);
    contact_hdr->uri = pjsip_parse_uri(tdata->pool, contact_uri.ptr, contact_uri.slen, 0);
    pjsip_msg_add_hdr(tdata->msg, (pjsip_hdr*)contact_hdr);

    // Create and add SDP offer
    status = sip_calling_create_sdp_offer(tdata->pool, config.local_ip,
                                         config.local_rtp_port,
                                         config.local_video_rtp_port,
                                         config.video_payload_type,
                                         &sdp_str);
    if (status != PJ_SUCCESS) {
        PJ_LOG(1,(THIS_FILE, "Failed to create SDP offer: %d", status));
        set_call_state(SIP_CALL_STATE_FAILED);
        return status;
    }

    // Add SDP body to INVITE
    pj_str_t content_type = pj_str("application");
    pj_str_t content_subtype = pj_str("sdp");
    body = pjsip_msg_body_create(tdata->pool, &content_type, &content_subtype, &sdp_str);
    tdata->msg->body = body;

    // Add Content-Type header
    pjsip_generic_string_hdr *ct_hdr;
    pj_str_t ct_name = pj_str("Content-Type");
    pj_str_t ct_value = pj_str("application/sdp");
    ct_hdr = pjsip_generic_string_hdr_create(tdata->pool, &ct_name, &ct_value);
    pjsip_msg_add_hdr(tdata->msg, (pjsip_hdr*)ct_hdr);

    release_outgoing_invite_tdata();
    pjsip_tx_data_add_ref(tdata);
    outgoing_invite_tdata = tdata;

    // Send INVITE
    status = pjsip_endpt_send_request_stateless(sip_endpt, tdata, NULL, NULL);
    if (status != PJ_SUCCESS) {
        PJ_LOG(1,(THIS_FILE, "Failed to send INVITE request: %d", status));
        set_call_state(SIP_CALL_STATE_FAILED);
        return status;
    }

    PJ_LOG(3,(THIS_FILE, "INVITE request sent to %s", config.target_uri));
    return PJ_SUCCESS;
}

static pj_status_t send_bye_request(void) {
    pjsip_tx_data *tdata;
    pj_status_t status;
    pjsip_method bye_method = *pjsip_get_bye_method();
    pj_str_t from_uri_str;
    pj_str_t to_uri_str;
    char from_uri_buf[128];
    pj_str_t target_uri_str;
    pj_str_t *bye_target;
    int retry_count;

    PJ_LOG(3,(THIS_FILE, "Sending BYE request"));

    if (current_session.call_id.slen == 0) {
        PJ_LOG(1,(THIS_FILE, "No Call-ID stored, cannot send BYE"));
        return PJ_EINVAL;
    }

    // Use Contact header if available for routing, otherwise use target/remote URI
    if (current_session.remote_contact.slen > 0) {
        bye_target = &current_session.remote_contact;
    } else if (current_session.direction == SIP_CALL_DIRECTION_OUTGOING) {
        // Must not point bye_target at a block-scoped compound literal: its
        // lifetime ends with this else-if block, leaving a dangling pointer that
        // is dereferenced later in pjsip_endpt_create_request. Use a function-
        // scope pj_str_t instead.
        target_uri_str = pj_str(config.target_uri);
        bye_target = &target_uri_str;
    } else {
        bye_target = &current_session.remote_uri;
    }

    // Set up From/To URIs based on call direction
    if (current_session.direction == SIP_CALL_DIRECTION_OUTGOING) {
        // For outgoing calls: we are From, they are To
        snprintf(from_uri_buf, sizeof(from_uri_buf), "sip:caller@%s:%d",
                 config.local_ip, config.local_sip_port);
        from_uri_str = pj_str(from_uri_buf);
        to_uri_str = pj_str(config.target_uri);
    } else {
        // For incoming calls: we are To, they are From
        snprintf(from_uri_buf, sizeof(from_uri_buf), "sip:wibox@%s:%d",
                 config.local_ip, config.local_sip_port);
        from_uri_str = pj_str(from_uri_buf);
        to_uri_str = current_session.remote_uri;
    }

    // Send BYE multiple times for reliability (UDP can drop packets)
    for (retry_count = 0; retry_count < 3; retry_count++) {
        status = pjsip_endpt_create_request(sip_endpt, &bye_method,
                                           bye_target, &from_uri_str, &to_uri_str,
                                           NULL, &current_session.call_id, -1, NULL, &tdata);

        if (status != PJ_SUCCESS) {
            PJ_LOG(1,(THIS_FILE, "Failed to create BYE request #%d: %d", retry_count + 1, status));
            continue;
        }

        // Set From tag (our tag)
        pjsip_from_hdr *from_hdr = (pjsip_from_hdr*)
            pjsip_msg_find_hdr(tdata->msg, PJSIP_H_FROM, NULL);
        if (from_hdr && current_session.local_tag.slen > 0) {
            pj_strdup(tdata->pool, &from_hdr->tag, &current_session.local_tag);
        }

        // Set To tag (their tag)
        pjsip_to_hdr *to_hdr = (pjsip_to_hdr*)
            pjsip_msg_find_hdr(tdata->msg, PJSIP_H_TO, NULL);
        if (to_hdr && current_session.remote_tag.slen > 0) {
            pj_strdup(tdata->pool, &to_hdr->tag, &current_session.remote_tag);
        }

        // Add Contact header
        pjsip_contact_hdr *contact_hdr;
        pj_str_t contact_uri;
        char contact_str[64];
        snprintf(contact_str, sizeof(contact_str), "<sip:wibox@%s:%d>",
                 config.local_ip, config.local_sip_port);
        pj_strdup2(tdata->pool, &contact_uri, contact_str);
        contact_hdr = pjsip_contact_hdr_create(tdata->pool);
        contact_hdr->uri = pjsip_parse_uri(tdata->pool, contact_uri.ptr, contact_uri.slen, 0);
        pjsip_msg_add_hdr(tdata->msg, (pjsip_hdr*)contact_hdr);

        // Send BYE
        status = pjsip_endpt_send_request_stateless(sip_endpt, tdata, NULL, NULL);
        if (status == PJ_SUCCESS) {
            PJ_LOG(3,(THIS_FILE, "BYE request #%d sent successfully", retry_count + 1));
        } else {
            PJ_LOG(1,(THIS_FILE, "Failed to send BYE request #%d: %d", retry_count + 1, status));
        }

        // Small delay between retries
        if (retry_count < 2) {
            usleep(50000); // 50ms delay
        }
    }

    return PJ_SUCCESS;
}

static pj_status_t sip_calling_terminate_call_locked(void) {
    if (current_session.state == SIP_CALL_STATE_IDLE) {
        return PJ_SUCCESS;  // Already idle
    }

    PJ_LOG(3,(THIS_FILE, "Terminating call (direction: %d, state: %d)",
              current_session.direction, current_session.state));

    if (current_session.state == SIP_CALL_STATE_ESTABLISHED) {
        // Send BYE for established calls (both incoming and outgoing)
        send_bye_request();
    } else if (current_session.direction == SIP_CALL_DIRECTION_OUTGOING &&
               (current_session.state == SIP_CALL_STATE_CALLING ||
                current_session.state == SIP_CALL_STATE_RINGING)) {
        // Cancel the pending INVITE so upstream proxies stop remote ringing.
        send_cancel_request();
    }

    set_call_state(SIP_CALL_STATE_IDLE);
    return PJ_SUCCESS;
}

static pj_status_t send_ack_request(pjsip_rx_data* rdata) {
    pjsip_tx_data *tdata;
    pj_status_t status;
    pjsip_method ack_method = *pjsip_get_ack_method();
    pj_str_t from_uri_str;
    pj_str_t target_uri_str;
    char from_uri_buf[128];

    (void)rdata;

    snprintf(from_uri_buf, sizeof(from_uri_buf), "sip:caller@%s:%d",
             config.local_ip, config.local_sip_port);
    from_uri_str = pj_str(from_uri_buf);
    target_uri_str = pj_str(config.target_uri);

    // Use Contact URI from 200 OK for ACK Request-URI
    pj_str_t *ack_target = &current_session.remote_contact;
    if (current_session.remote_contact.slen == 0) {
        ack_target = &target_uri_str;
    }

    // Use the SAME CSeq as the original INVITE
    status = pjsip_endpt_create_request(sip_endpt, &ack_method,
                                       ack_target,
                                       &from_uri_str,
                                       &target_uri_str,
                                       NULL,
                                       &current_session.call_id,
                                       current_session.invite_cseq,  // SAME CSeq as INVITE
                                       NULL, &tdata);

    if (status != PJ_SUCCESS) {
        PJ_LOG(1,(THIS_FILE, "Failed to create ACK request: %d", status));
        return status;
    }

    // Set From tag (our tag)
    pjsip_from_hdr *from_hdr = (pjsip_from_hdr*)
        pjsip_msg_find_hdr(tdata->msg, PJSIP_H_FROM, NULL);
    if (from_hdr) {
        pj_strdup(tdata->pool, &from_hdr->tag, &current_session.local_tag);
    }

    // Set To tag (their tag from 200 OK)
    pjsip_to_hdr *to_hdr = (pjsip_to_hdr*)
        pjsip_msg_find_hdr(tdata->msg, PJSIP_H_TO, NULL);
    if (to_hdr) {
        pj_strdup(tdata->pool, &to_hdr->tag, &current_session.remote_tag);
    }

    PJ_LOG(3,(THIS_FILE, "Sending ACK with CSeq: %d", current_session.invite_cseq));

    // Send ACK
    status = pjsip_endpt_send_request_stateless(sip_endpt, tdata, NULL, NULL);
    if (status == PJ_SUCCESS) {
        PJ_LOG(3,(THIS_FILE, "ACK request sent successfully"));
    } else {
        PJ_LOG(1,(THIS_FILE, "Failed to send ACK request: %d", status));
    }

    return status;
}

static sip_call_state_t sip_calling_get_state_locked(void) {
    return current_session.state;
}

static pj_bool_t sip_calling_is_call_active_locked(void) {
    return (current_session.state != SIP_CALL_STATE_IDLE);
}

static const sip_call_session_t* sip_calling_get_session_locked(void) {
    if (current_session.state == SIP_CALL_STATE_IDLE) {
        return NULL;
    }
    return &current_session;
}

static pj_bool_t sip_calling_check_timeout_locked(void) {
    if (current_session.state == SIP_CALL_STATE_CALLING ||
        current_session.state == SIP_CALL_STATE_RINGING) {

        time_t now = time(NULL);
        if (now - current_session.call_start_time >= config.call_timeout_seconds) {
            PJ_LOG(2,(THIS_FILE, "Outgoing call timeout after %d seconds", config.call_timeout_seconds));
            if (current_session.direction == SIP_CALL_DIRECTION_OUTGOING) {
                send_cancel_request();
            }
            set_call_state(SIP_CALL_STATE_IDLE);  // Go directly to IDLE
            return PJ_TRUE;
        }
    }
    return PJ_FALSE;
}

static pj_bool_t sip_calling_handle_response_locked(pjsip_rx_data *rdata) {
    pjsip_cid_hdr *cid_hdr;

    // Check if this response is for our outgoing call
    if (current_session.state == SIP_CALL_STATE_IDLE ||
        current_session.direction != SIP_CALL_DIRECTION_OUTGOING) {
        return PJ_FALSE;  // Not handling any outgoing calls
    }

    cid_hdr = (pjsip_cid_hdr*)pjsip_msg_find_hdr(rdata->msg_info.msg, PJSIP_H_CALL_ID, NULL);
    if (!cid_hdr || pj_strcmp(&cid_hdr->id, &current_session.call_id) != 0) {
        return PJ_FALSE;  // Not our call
    }

    int status_code = rdata->msg_info.msg->line.status.code;
    PJ_LOG(3,(THIS_FILE, "Received response %d for outgoing call", status_code));

    // Check for duplicate 200 OK when already established
    if (status_code == 200 && current_session.state == SIP_CALL_STATE_ESTABLISHED) {
        PJ_LOG(3,(THIS_FILE, "Sending ACK for duplicate 200 OK"));
        send_ack_request(rdata);
        return PJ_TRUE;
    }

    if (status_code >= 100 && status_code < 200) {
        // Provisional responses
        if (status_code == 180 || status_code == 183) {
            set_call_state(SIP_CALL_STATE_RINGING);
        }
    } else if (status_code == 200) {
        // Call accepted
        PJ_LOG(3,(THIS_FILE, "Call accepted (200 OK)"));

        // Store dialog information from response
        store_dialog_info_from_response(rdata);

        // Parse SDP answer
        if (rdata->msg_info.msg->body && rdata->msg_info.msg->body->data) {
            char *sdp_content = (char*)rdata->msg_info.msg->body->data;
            sip_calling_parse_sdp_answer(sdp_content,
                                         &current_session.remote_rtp_port,
                                         &current_session.remote_dtmf_payload_type,
                                         &current_session.remote_video_rtp_port,
                                         &current_session.remote_video_payload_type);
        }

        // Send ACK
        send_ack_request(rdata);

        // Set state to established (this will trigger audio callback)
        set_call_state(SIP_CALL_STATE_ESTABLISHED);

    } else if (status_code >= 300) {
        // Call failed
        PJ_LOG(2,(THIS_FILE, "Call failed with status %d", status_code));
        set_call_state(SIP_CALL_STATE_IDLE);  // Go directly to IDLE
    }

    return PJ_TRUE;
}

pj_status_t sip_calling_create_sdp_offer(pj_pool_t* mem_pool,
                                        const char* local_ip,
                                        int local_rtp_port,
                                        int local_video_rtp_port,
                                        int video_payload_type,
                                        pj_str_t* sdp_str) {
    char sdp_body[768];

    if (!mem_pool || !sdp_str ||
        sip_sdp_build(local_ip, local_rtp_port, local_video_rtp_port,
                      video_payload_type, sdp_body, sizeof(sdp_body)) != 0) {
        return PJ_EINVAL;
    }

    PJ_LOG(3,(THIS_FILE, "Local SDP:\n%s", sdp_body));
    pj_strdup2(mem_pool, sdp_str, sdp_body);
    return PJ_SUCCESS;
}

pj_status_t sip_calling_parse_sdp_answer(const char* sdp_content,
                                         int* remote_rtp_port,
                                         int* remote_dtmf_payload_type,
                                         int* remote_video_rtp_port,
                                         int* remote_video_payload_type) {
    if (sip_sdp_parse(sdp_content, remote_rtp_port,
                      remote_dtmf_payload_type, remote_video_rtp_port,
                      remote_video_payload_type) != 0) {
        return PJ_EINVAL;
    }

    PJ_LOG(3,(THIS_FILE, "Remote RTP ports: audio=%d video=%d",
              *remote_rtp_port, *remote_video_rtp_port));
    return PJ_SUCCESS;
}

void sip_calling_cleanup(void) {
    if (current_session.state != SIP_CALL_STATE_IDLE) {
        sip_calling_terminate_call();
    }

    // Reset state
    memset(&current_session, 0, sizeof(sip_call_session_t));
    current_session.state = SIP_CALL_STATE_IDLE;
    current_session.direction = SIP_CALL_DIRECTION_NONE;

    state_callback = NULL;
    audio_callback = NULL;
    callback_user_data = NULL;

    PJ_LOG(3,(THIS_FILE, "Unified SIP calling module cleaned up"));
}

/* ---- Public entry points: serialize session access under session_mutex ----
 * The real logic lives in the *_locked variants above; these thin wrappers hold
 * the recursive session_mutex so concurrent callers (pjsip / serial / MQTT-DING
 * threads) cannot observe or produce a half-updated current_session. */
pj_status_t sip_calling_make_call(void) {
    pj_status_t r; session_lock(); r = sip_calling_make_call_locked(); session_unlock(); return r;
}
pj_status_t sip_calling_handle_incoming_invite(pjsip_rx_data *rdata) {
    pj_status_t r; session_lock(); r = sip_calling_handle_incoming_invite_locked(rdata); session_unlock(); return r;
}
pj_status_t sip_calling_handle_incoming_ack(pjsip_rx_data *rdata) {
    pj_status_t r; session_lock(); r = sip_calling_handle_incoming_ack_locked(rdata); session_unlock(); return r;
}
pj_status_t sip_calling_handle_incoming_bye(pjsip_rx_data *rdata) {
    pj_status_t r; session_lock(); r = sip_calling_handle_incoming_bye_locked(rdata); session_unlock(); return r;
}
pj_status_t sip_calling_handle_incoming_cancel(pjsip_rx_data *rdata) {
    pj_status_t r; session_lock(); r = sip_calling_handle_incoming_cancel_locked(rdata); session_unlock(); return r;
}
pj_status_t sip_calling_terminate_call(void) {
    pj_status_t r; session_lock(); r = sip_calling_terminate_call_locked(); session_unlock(); return r;
}
sip_call_state_t sip_calling_get_state(void) {
    sip_call_state_t r; session_lock(); r = sip_calling_get_state_locked(); session_unlock(); return r;
}
pj_bool_t sip_calling_is_call_active(void) {
    pj_bool_t r; session_lock(); r = sip_calling_is_call_active_locked(); session_unlock(); return r;
}
const sip_call_session_t* sip_calling_get_session(void) {
    const sip_call_session_t* r; session_lock(); r = sip_calling_get_session_locked(); session_unlock(); return r;
}
pj_bool_t sip_calling_check_timeout(void) {
    pj_bool_t r; session_lock(); r = sip_calling_check_timeout_locked(); session_unlock(); return r;
}
pj_bool_t sip_calling_handle_response(pjsip_rx_data *rdata) {
    pj_bool_t r; session_lock(); r = sip_calling_handle_response_locked(rdata); session_unlock(); return r;
}

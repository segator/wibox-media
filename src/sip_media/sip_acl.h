#ifndef WIBOX_SIP_ACL_H
#define WIBOX_SIP_ACL_H

#include <stddef.h>
#include <stdint.h>

/*
 * SIP peer allow-list.
 *
 * The list is a comma- or whitespace-separated set of tokens:
 *   auto        the IPv4 host of outgoing_call_target, but only while
 *               outgoing SIP calls are enabled; with outgoing calls
 *               disabled it matches nothing
 *   any or *    every source (legacy, trusted-LAN behaviour)
 *   A.B.C.D     one IPv4 address
 *   A.B.C.D/N   an IPv4 CIDR block
 *
 * An empty list means "auto". Loopback sources are always accepted.
 */

#define SIP_ACL_DENY 0
#define SIP_ACL_ALLOW 1

/* How the "auto" token was resolved (reported through auto_state). */
#define SIP_ACL_AUTO_UNUSED 0      /* no auto token, or resolved to an IPv4 */
#define SIP_ACL_AUTO_UNRESOLVED 1  /* target host is not IPv4: accepts all */
#define SIP_ACL_AUTO_DISABLED 2    /* outgoing calls off: auto matches none */

/* Copy the host part of a sip:/sips: URI into host. Returns 0 on success. */
int sip_acl_uri_host(const char *uri, char *host, size_t host_size);

/* Returns 0 when every token is valid, otherwise the number of bad tokens. */
int sip_acl_validate(const char *allowed_peers);

/*
 * Decide whether a request or response from peer_addr (network byte order)
 * is accepted. outgoing_enabled tells whether "auto" may use target_uri.
 * *auto_state reports SIP_ACL_AUTO_UNRESOLVED when the target host is not an
 * IPv4 literal (peer accepted, caller should warn) and SIP_ACL_AUTO_DISABLED
 * when "auto" matched nothing because outgoing calls are disabled.
 */
int sip_acl_peer_allowed(const char *allowed_peers, const char *target_uri,
                         int outgoing_enabled, uint32_t peer_addr,
                         int *auto_state);

/*
 * Returns SIP_ACL_AUTO_DISABLED when the list can only match through "auto"
 * and outgoing calls are disabled, i.e. no peer (except loopback) is allowed.
 */
int sip_acl_auto_only_disabled(const char *allowed_peers, int outgoing_enabled);

#endif

#ifndef WIBOX_SIP_ACL_H
#define WIBOX_SIP_ACL_H

#include <stddef.h>
#include <stdint.h>

/*
 * SIP peer allow-list.
 *
 * The list is a comma- or whitespace-separated set of tokens:
 *   auto        the IPv4 host of the configured outgoing_call_target
 *   any or *    every source (legacy, trusted-LAN behaviour)
 *   A.B.C.D     one IPv4 address
 *   A.B.C.D/N   an IPv4 CIDR block
 *
 * An empty list means "auto". Loopback sources are always accepted.
 */

#define SIP_ACL_DENY 0
#define SIP_ACL_ALLOW 1

/* Copy the host part of a sip:/sips: URI into host. Returns 0 on success. */
int sip_acl_uri_host(const char *uri, char *host, size_t host_size);

/* Returns 0 when every token is valid, otherwise the number of bad tokens. */
int sip_acl_validate(const char *allowed_peers);

/*
 * Decide whether a request or response from peer_addr (network byte order)
 * is accepted. When "auto" cannot be resolved because the target host is not
 * an IPv4 literal, the peer is accepted and *auto_unresolved is set to 1 so
 * the caller can warn that the list should be set explicitly.
 */
int sip_acl_peer_allowed(const char *allowed_peers, const char *target_uri,
                         uint32_t peer_addr, int *auto_unresolved);

#endif

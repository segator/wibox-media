#include "sip_acl.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SIP_ACL_TOKEN_MAX 64

int sip_acl_uri_host(const char *uri, char *host, size_t host_size)
{
    const char *start;
    const char *end;
    const char *at;
    size_t len;

    if (!uri || !host || host_size == 0) return -1;
    host[0] = '\0';

    while (*uri && (isspace((unsigned char)*uri) || *uri == '<')) uri++;
    if (strncasecmp(uri, "sips:", 5) == 0) {
        uri += 5;
    } else if (strncasecmp(uri, "sip:", 4) == 0) {
        uri += 4;
    } else {
        return -1;
    }

    start = uri;
    end = start + strcspn(start, ";?>");
    at = memchr(start, '@', (size_t)(end - start));
    if (at) start = at + 1;

    if (*start == '[') {
        const char *close = memchr(start, ']', (size_t)(end - start));
        if (!close) return -1;
        start++;
        end = close;
    } else {
        end = start + strcspn(start, ":;?> \t");
    }

    len = (size_t)(end - start);
    if (len == 0 || len >= host_size) return -1;
    memcpy(host, start, len);
    host[len] = '\0';
    return 0;
}

static int parse_ipv4(const char *text, uint32_t *addr)
{
    struct in_addr value;

    if (inet_pton(AF_INET, text, &value) != 1) return -1;
    *addr = value.s_addr;
    return 0;
}

/* Returns 1 when token matches, 0 when not, -1 when the token is invalid. */
static int token_matches(const char *token, const char *target_uri,
                         uint32_t peer_addr, int *auto_unresolved)
{
    char copy[SIP_ACL_TOKEN_MAX];
    char host[SIP_ACL_TOKEN_MAX];
    char *slash;
    uint32_t network;
    uint32_t mask;
    long prefix = 32;

    if (strcasecmp(token, "any") == 0 || strcmp(token, "*") == 0) {
        return 1;
    }
    if (strcasecmp(token, "auto") == 0) {
        uint32_t target_addr;

        if (!target_uri || sip_acl_uri_host(target_uri, host, sizeof(host)) != 0 ||
            parse_ipv4(host, &target_addr) != 0) {
            if (auto_unresolved) *auto_unresolved = 1;
            return 1;
        }
        return target_addr == peer_addr;
    }

    if (strlen(token) >= sizeof(copy)) return -1;
    strcpy(copy, token);
    slash = strchr(copy, '/');
    if (slash) {
        char *endptr;

        *slash = '\0';
        if (!slash[1]) return -1;
        prefix = strtol(slash + 1, &endptr, 10);
        if (*endptr != '\0' || prefix < 0 || prefix > 32) return -1;
    }
    if (parse_ipv4(copy, &network) != 0) return -1;
    mask = prefix == 0 ? 0U : htonl(0xffffffffU << (32 - prefix));
    return (network & mask) == (peer_addr & mask);
}

/*
 * Walk the list; callback semantics are folded into two modes so validation
 * and matching share the tokenizer.
 */
static int walk_tokens(const char *list, const char *target_uri,
                       uint32_t peer_addr, int *auto_unresolved,
                       int validate_only)
{
    const char *p = list ? list : "";
    int saw_token = 0;
    int invalid = 0;

    for (;;) {
        char token[SIP_ACL_TOKEN_MAX];
        size_t len;
        int result;

        while (*p && (isspace((unsigned char)*p) || *p == ',')) p++;
        if (!*p) break;
        len = strcspn(p, ", \t\r\n");
        saw_token = 1;
        if (len >= sizeof(token)) {
            invalid++;
            p += len;
            continue;
        }
        memcpy(token, p, len);
        token[len] = '\0';
        p += len;

        result = token_matches(token, target_uri, peer_addr, auto_unresolved);
        if (result < 0) {
            invalid++;
        } else if (result > 0 && !validate_only) {
            return SIP_ACL_ALLOW;
        }
    }

    if (!saw_token) {
        if (validate_only) return 0;
        return token_matches("auto", target_uri, peer_addr, auto_unresolved) > 0 ?
               SIP_ACL_ALLOW : SIP_ACL_DENY;
    }
    return validate_only ? invalid : SIP_ACL_DENY;
}

int sip_acl_validate(const char *allowed_peers)
{
    return walk_tokens(allowed_peers, NULL, 0, NULL, 1);
}

int sip_acl_peer_allowed(const char *allowed_peers, const char *target_uri,
                         uint32_t peer_addr, int *auto_unresolved)
{
    if (auto_unresolved) *auto_unresolved = 0;
    if ((ntohl(peer_addr) >> 24) == 127U) return SIP_ACL_ALLOW;
    return walk_tokens(allowed_peers, target_uri, peer_addr, auto_unresolved, 0);
}

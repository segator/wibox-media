#include "sip_acl.h"

#include <arpa/inet.h>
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

static uint32_t ip(const char *text)
{
    struct in_addr value;
    CHECK(inet_pton(AF_INET, text, &value) == 1);
    return value.s_addr;
}

static void test_uri_host(void)
{
    char host[64];

    CHECK(sip_acl_uri_host("sip:1000@192.0.2.31:5060", host, sizeof(host)) == 0);
    CHECK(strcmp(host, "192.0.2.31") == 0);
    CHECK(sip_acl_uri_host("<sips:pbx.example.test;transport=tls>", host, sizeof(host)) == 0);
    CHECK(strcmp(host, "pbx.example.test") == 0);
    CHECK(sip_acl_uri_host("SIP:192.0.2.40", host, sizeof(host)) == 0);
    CHECK(strcmp(host, "192.0.2.40") == 0);
    CHECK(sip_acl_uri_host("sip:user@[2001:db8::1]:5060", host, sizeof(host)) == 0);
    CHECK(strcmp(host, "2001:db8::1") == 0);
    CHECK(sip_acl_uri_host("sip:user@[2001:db8::1", host, sizeof(host)) == -1);
    CHECK(sip_acl_uri_host("tel:+3412345", host, sizeof(host)) == -1);
    CHECK(sip_acl_uri_host("sip:", host, sizeof(host)) == -1);
    CHECK(sip_acl_uri_host(NULL, host, sizeof(host)) == -1);
    CHECK(sip_acl_uri_host("sip:192.0.2.1", host, 4) == -1);
}

static void test_validation(void)
{
    char long_token[100];

    CHECK(sip_acl_validate(NULL) == 0);
    CHECK(sip_acl_validate("") == 0);
    CHECK(sip_acl_validate("auto") == 0);
    CHECK(sip_acl_validate(" auto, 192.0.2.5  198.51.100.0/24,any,*") == 0);
    CHECK(sip_acl_validate("pbx.example.test") == 1);
    CHECK(sip_acl_validate("192.0.2.0/33,192.0.2.0/,192.0.2.0/x") == 3);
    memset(long_token, 'a', sizeof(long_token) - 1);
    long_token[sizeof(long_token) - 1] = '\0';
    CHECK(sip_acl_validate(long_token) == 1);
}

static void test_matching(void)
{
    const char *target = "sip:1000@192.0.2.31:5060";
    int unresolved = -1;

    /* Default/auto: only the PBX from outgoing_call_target. */
    CHECK(sip_acl_peer_allowed("auto", target, ip("192.0.2.31"), &unresolved) == SIP_ACL_ALLOW);
    CHECK(unresolved == 0);
    CHECK(sip_acl_peer_allowed("auto", target, ip("192.0.2.99"), &unresolved) == SIP_ACL_DENY);
    CHECK(sip_acl_peer_allowed("", target, ip("192.0.2.31"), NULL) == SIP_ACL_ALLOW);
    CHECK(sip_acl_peer_allowed(NULL, target, ip("192.0.2.99"), NULL) == SIP_ACL_DENY);

    /* Loopback is always local. */
    CHECK(sip_acl_peer_allowed("auto", target, ip("127.0.0.1"), NULL) == SIP_ACL_ALLOW);

    /* Widening the list. */
    CHECK(sip_acl_peer_allowed("auto,198.51.100.0/24", target, ip("198.51.100.77"), NULL) == SIP_ACL_ALLOW);
    CHECK(sip_acl_peer_allowed("auto,198.51.100.0/24", target, ip("198.51.101.1"), NULL) == SIP_ACL_DENY);
    CHECK(sip_acl_peer_allowed("203.0.113.9", target, ip("203.0.113.9"), NULL) == SIP_ACL_ALLOW);
    CHECK(sip_acl_peer_allowed("203.0.113.9", target, ip("192.0.2.31"), NULL) == SIP_ACL_DENY);
    CHECK(sip_acl_peer_allowed("0.0.0.0/0", target, ip("203.0.113.1"), NULL) == SIP_ACL_ALLOW);
    CHECK(sip_acl_peer_allowed("any", target, ip("203.0.113.1"), NULL) == SIP_ACL_ALLOW);
    CHECK(sip_acl_peer_allowed("*", target, ip("203.0.113.1"), NULL) == SIP_ACL_ALLOW);

    /* Invalid entries never match. */
    CHECK(sip_acl_peer_allowed("bogus,192.0.2.0/40", target, ip("192.0.2.31"), NULL) == SIP_ACL_DENY);

    /* Hostname target: auto cannot be resolved and stays permissive. */
    unresolved = 0;
    CHECK(sip_acl_peer_allowed("auto", "sip:1000@pbx.example.test", ip("203.0.113.1"),
                               &unresolved) == SIP_ACL_ALLOW);
    CHECK(unresolved == 1);
    unresolved = 0;
    CHECK(sip_acl_peer_allowed("192.0.2.5", "sip:1000@pbx.example.test", ip("203.0.113.1"),
                               &unresolved) == SIP_ACL_DENY);
    CHECK(unresolved == 0);
    CHECK(sip_acl_peer_allowed("auto", NULL, ip("203.0.113.1"), &unresolved) == SIP_ACL_ALLOW);
}

int main(void)
{
    test_uri_host();
    test_validation();
    test_matching();
    puts("RESULT sip_acl PASS");
    return 0;
}

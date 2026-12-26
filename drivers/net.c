/* Ethernet + ARP + IPv4 + UDP, just enough of each to get one datagram onto
   the wire and resolve a MAC first. All three headers are defined here
   together rather than split into eth.c/arp.c/ip.c/udp.c since the roadmap
   scopes them as one "minimal stack" item and they're small enough that
   splitting them now would just be more files to keep in sync for no
   present benefit; split later if any one of them grows real complexity. */
#include "net.h"

/* A kernel may point this at a function that keeps its keyboard alive: every client wait loop calls it once a pass
   (arch/arm64/ask.c sets it while `sam` waits for an answer, so the prompt stays usable). Null on i386 and in host builds. */
void (*net_idle)(void);
void (*net_progress)(const char *reply, unsigned have);   /* 26.18.0: a long download's bytes so far, for whoever shows them (update.c) */
#define NET_IDLE() do { if (net_idle) net_idle(); } while (0)
/* 26.19.0 (arch/arm64/nettask.c): net_enter runs at every way into the one connection, so work that is using it can finish
   first; net_abort makes every client wait give up at once, as at its deadline. Both stay null on i386 and the host. */
void (*net_enter)(void);
int net_abort;
#define NET_ENTER() do { if (net_enter) net_enter(); } while (0)
#ifdef NET_NIC   /* a build that brings its own card (ARM64): nic.h is the whole hardware interface */
#include "nic.h"
#else
#include "rtl8139.h"
#include "e1000.h"
#include "ne2k.h"
#include "irq.h"
#include "serial.h"
#endif

typedef unsigned int   u32;
typedef unsigned short u16;
typedef unsigned char  u8;

static u16 htons(u16 v) { return (u16)((v << 8) | (v >> 8)); }
static u32 htonl(u32 v) { return (v << 24) | ((v & 0xFF00) << 8) | ((v & 0xFF0000) >> 8) | (v >> 24); }

static u8 our_mac[6];
static u32 our_ip = 0;

/* Everything below this file used to call rtl8139_send/rtl8139_receive
   directly by name, the only NIC this kernel had a driver for. That's
   exactly why the landing page's browser demo (v86, a JS/wasm x86
   emulator) never showed live network activity: v86 doesn't emulate
   RTL8139 hardware at all (confirmed by grep, zero hits anywhere in
   landing/v86/libv86.js), it emulates an NE2000-compatible card instead
   (drivers/ne2k.c). This indirection is the fix: every call site below
   goes through active_send/active_receive, whichever driver net_init
   actually found a card for, so the entire Ethernet/ARP/IP/TCP stack
   above stays exactly as hardware-agnostic as it already was in spirit,
   just not yet in fact. */
typedef int (*nic_send_fn)(const void *data, u32 len);
typedef u32 (*nic_receive_fn)(void *buf, u32 maxlen);
static nic_send_fn    active_send = 0;
static nic_receive_fn active_receive = 0;

/* Every wait loop in this file used to be a plain iteration count, tuned
   by guessing how many empty polls a given wait "should" need. That's
   fundamentally broken: how long N iterations take in real time depends on
   host CPU load, which varies (found exactly this way: the same 50,000,000
   iteration budget covered a ~300ms DNS reply fine one run and, under
   heavier host load from a local LLM generating text, let a real inbound
   SYN sit unanswered long enough that curl's own timeout gave up first).
   ticks() is the PIT-driven counter from v1 (nominally 100/sec), a real
   improvement since it measures actual elapsed time instead of counting
   meaningless loop spins, but it still isn't a perfect wall clock in this
   environment: confirmed by direct measurement (a debug print inside the
   wait loop) that ticks() genuinely advances the whole time, just at
   roughly 40/sec instead of 100 under heavy host CPU load, because QEMU's
   own process wasn't getting scheduled by the host often enough to
   deliver its virtual PIT interrupt on time. Not a kernel bug, an
   environment one, budgets below have real margin built in for it. */
#define LAN_TIMEOUT_TICKS         600   /* ~5-15s depending on host load: same-LAN ARP is near-instant either way */
#define WAN_TIMEOUT_TICKS        2000   /* ~20-50s: a real internet round trip */
#define SLOW_REPLY_TIMEOUT_TICKS 15000  /* ~2.5-6min: local LLM generation time under load */
#define SERVE_TIMEOUT_TICKS      30000  /* ~5-12min: however long a human takes to connect, on a loaded host */

struct eth_header {
    u8  dest[6];
    u8  src[6];
    u16 ethertype;
} __attribute__((packed));

#define ETHERTYPE_ARP 0x0806
#define ETHERTYPE_IP  0x0800

struct arp_packet {
    u16 htype, ptype;
    u8  hlen, plen;
    u16 oper;
    u8  sender_mac[6]; u32 sender_ip;
    u8  target_mac[6]; u32 target_ip;
} __attribute__((packed));

struct ip_header {
    u8  version_ihl;
    u8  tos;
    u16 total_length;
    u16 id;
    u16 flags_fragment;
    u8  ttl;
    u8  protocol;
    u16 checksum;
    u32 src_ip, dst_ip;
} __attribute__((packed));

struct udp_header {
    u16 src_port, dst_port, length, checksum;
} __attribute__((packed));

static u16 checksum16(const void *data, u32 len) {
    u32 sum = 0;
    const u16 *p = data;
    while (len > 1) { sum += *p++; len -= 2; }
    if (len) sum += *(const u8 *)p;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}

/* Probes for a real NIC and initializes whichever one it finds: RTL8139
   first (real hardware, and what native QEMU's -net nic,model=rtl8139
   path already uses), falling back to NE2000/RTL8029 (what v86 and QEMU's
   own ne2k_pci model emulate) if no RTL8139 turns up. Every caller used to
   have to call rtl8139_init() itself before net_init(ip); that two-step
   dance is gone, net_init now owns NIC discovery so a single call site
   works unchanged against real hardware, native QEMU, or the v86 browser
   demo. Returns 1 if a NIC was found and initialized, 0 if neither driver
   found a card (no NIC present at all). */
static int net_err = NET_ERR_NONE;
int net_last_error(void) { return net_err; }
const char *net_error_name(int err) {
    switch (err) {
        case NET_ERR_NONE: return "ok";
        case NET_ERR_SEND: return "send";
        case NET_ERR_ARP_TIMEOUT: return "no route";
        case NET_ERR_DNS_TIMEOUT: return "dns timeout";
        case NET_ERR_DNS_NXDOMAIN: return "no such host";
        case NET_ERR_CONNECT_TIMEOUT: return "connect timeout";
        case NET_ERR_REPLY_TIMEOUT: return "reply timeout";
        default: return "unknown";
    }
}

/* ---- DHCP (RFC 2131 minimum): DISCOVER/OFFER/REQUEST/ACK over UDP 68->67,
   broadcast both ways since the client has no IP (and often no ARP entry
   for it either) until the exchange finishes. Real routers only hand out
   a lease to a client that does this whole 4-step dance; a bare "ask the
   gateway for an address" ARP-style shortcut isn't DHCP and most routers
   (and QEMU SLIRP's own dhcp server) just won't answer it. Runs once at
   net_init, before our_ip is considered final; falls back to net_init's
   caller-supplied fixed IP (unchanged behavior) if no server ever answers,
   so a real network with no DHCP server, or `nodhcp` on the command line,
   boots exactly as this kernel always has. */
#define DHCP_SERVER_PORT 67
#define DHCP_CLIENT_PORT 68
#define DHCP_MAGIC_COOKIE 0x63825363u
#define DHCP_MSG_DISCOVER 1
#define DHCP_MSG_OFFER    2
#define DHCP_MSG_REQUEST  3
#define DHCP_MSG_ACK      5
#define DHCP_MSG_NAK      6
#define DHCP_TIMEOUT_TICKS 300 /* ~2.5-7s per attempt depending on host load; SLIRP's dhcpd answers near-instantly */
#define DHCP_RETRIES 3

struct dhcp_packet {
    u8  op, htype, hlen, hops;
    u32 xid;
    u16 secs, flags;
    u32 ciaddr, yiaddr, siaddr, giaddr;
    u8  chaddr[16];
    u8  sname[64];
    u8  file[128];
    u32 magic_cookie;
    u8  options[64];
} __attribute__((packed));

/* One UDP datagram as a broadcast frame: dest MAC ff:ff:ff:ff:ff:ff, no ARP. Bypasses udp_send/resolve_next_hop
   entirely -- both assume a real our_ip and a real ARP-resolvable next hop, neither of which exist yet during DHCP's
   DISCOVER. DHCP sends from 0.0.0.0 to 255.255.255.255; udp_group_ask from our
   lease to a group address. */
static int udp_broadcast_frame(u32 src_ip, u32 dst_ip, u16 src_port, u16 dst_port, const void *data, u32 len) {
    u8 frame[sizeof(struct eth_header) + sizeof(struct ip_header) + sizeof(struct udp_header) + sizeof(struct dhcp_packet)];
    if (len > sizeof(struct dhcp_packet)) return 0;
    struct eth_header *eth = (struct eth_header *)frame;
    struct ip_header  *ip  = (struct ip_header *)(frame + sizeof(*eth));
    struct udp_header *udp = (struct udp_header *)(frame + sizeof(*eth) + sizeof(*ip));
    u8 *payload = frame + sizeof(*eth) + sizeof(*ip) + sizeof(*udp);

    for (int i = 0; i < 6; i++) { eth->dest[i] = 0xFF; eth->src[i] = our_mac[i]; }
    if ((dst_ip >> 28) == 0xE) {   /* 13.12.0: a multicast group's own MAC, 01:00:5e and its low 23 bits (mDNS, 224.0.0.251) */
        eth->dest[0] = 0x01; eth->dest[1] = 0x00; eth->dest[2] = 0x5E;
        eth->dest[3] = (u8)((dst_ip >> 16) & 0x7F); eth->dest[4] = (u8)(dst_ip >> 8); eth->dest[5] = (u8)dst_ip;
    }
    eth->ethertype = htons(ETHERTYPE_IP);

    u16 udp_len = (u16)(sizeof(*udp) + len);
    u16 ip_len  = (u16)(sizeof(*ip) + udp_len);

    ip->version_ihl = 0x45;
    ip->tos = 0;
    ip->total_length = htons(ip_len);
    ip->id = 0;
    ip->flags_fragment = 0;
    ip->ttl = (dst_ip >> 28) == 0xE ? 255 : 64;   /* mDNS wants 255 */
    ip->protocol = 17;
    ip->checksum = 0;
    ip->src_ip = htonl(src_ip);
    ip->dst_ip = htonl(dst_ip);
    ip->checksum = checksum16(ip, sizeof(*ip));

    udp->src_port = htons(src_port);
    udp->dst_port = htons(dst_port);
    udp->length = htons(udp_len);
    udp->checksum = 0;

    const u8 *src = (const u8 *)data;
    for (u32 i = 0; i < len; i++) payload[i] = src[i];

    u32 frame_len = sizeof(*eth) + ip_len;
    if (frame_len < 60) frame_len = 60;
    return active_send(frame, frame_len);
}

/* Sends one DHCP message: src IP 0.0.0.0 (we don't have one yet, or are just confirming an offer), dest IP
   255.255.255.255. */
static int dhcp_send(const struct dhcp_packet *pkt, u32 opt_len) {
    u32 dhcp_len = (u32)(sizeof(struct dhcp_packet) - sizeof(((struct dhcp_packet *)0)->options)) + opt_len;
    return udp_broadcast_frame(0, 0xFFFFFFFFu, DHCP_CLIENT_PORT, DHCP_SERVER_PORT, pkt, dhcp_len);
}

/* Scans a received DHCP packet's options for tag, returns a pointer to its
   value (val_len filled in) or 0 if not present / truncated. */
static const u8 *dhcp_find_option(const u8 *opts, u32 opts_len, u8 tag, u8 *val_len) {
    u32 i = 0;
    while (i < opts_len) {
        u8 t = opts[i];
        if (t == 0xFF) break;      /* end */
        if (t == 0) { i++; continue; } /* pad */
        if (i + 1 >= opts_len) break;
        u8 len = opts[i + 1];
        if (i + 2 + len > opts_len) break;
        if (t == tag) { *val_len = len; return opts + i + 2; }
        i += 2 + len;
    }
    return 0;
}

static void serial_put_ip(u32 ip) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        u8 byte = (u8)(ip >> shift);
        char digits[4]; int n = 0;
        if (byte == 0) digits[n++] = '0';
        while (byte) { digits[n++] = (char)('0' + (byte % 10)); byte /= 10; }
        char out[4]; for (int k = 0; k < n; k++) out[k] = digits[n - 1 - k]; out[n] = 0;
        serial_puts(out);
        if (shift) serial_puts(".");
    }
}

/* Runs the full DISCOVER -> OFFER -> REQUEST -> ACK exchange. On success,
   fills ip_out/mask_out/gw_out/dns_out (host byte order, dns/gw default to
   0 if the server's ACK didn't include them) and returns 1. Retries
   DHCP_RETRIES times with a fresh transaction ID each attempt (a real
   router can drop a broadcast, and this is exactly the "retry with a
   timeout" the DHCP spec expects of every client). Returns 0 if nothing
   ever answers. */
static int dhcp_negotiate(u32 *ip_out, u32 *mask_out, u32 *gw_out, u32 *dns_out) {
    u8 rx[1514];

    for (int attempt = 0; attempt < DHCP_RETRIES; attempt++) {
        u32 xid = ticks() + (u32)attempt * 7919u + 1u;

        struct dhcp_packet disc = {0};
        disc.op = 1; disc.htype = 1; disc.hlen = 6; disc.hops = 0;
        disc.xid = htonl(xid);
        disc.flags = htons(0x8000); /* broadcast flag: we can't receive a unicast reply, we have no IP yet */
        for (int i = 0; i < 6; i++) disc.chaddr[i] = our_mac[i];
        disc.magic_cookie = htonl(DHCP_MAGIC_COOKIE);
        u32 op = 0;
        disc.options[op++] = 53; disc.options[op++] = 1; disc.options[op++] = DHCP_MSG_DISCOVER;
        disc.options[op++] = 55; disc.options[op++] = 3; disc.options[op++] = 1; disc.options[op++] = 3; disc.options[op++] = 6; /* param request: subnet, router, DNS */
        disc.options[op++] = 0xFF;
        if (!dhcp_send(&disc, op)) continue;

        u32 offered_ip = 0, server_id = 0;
        u32 deadline = ticks() + DHCP_TIMEOUT_TICKS;
        while (ticks() < deadline && !net_abort) {
            NET_IDLE();
            u32 n = active_receive(rx, sizeof(rx));
            if (n < sizeof(struct eth_header) + sizeof(struct ip_header) + sizeof(struct udp_header) + 240) continue;
            struct eth_header *eth = (struct eth_header *)rx;
            if (eth->ethertype != htons(ETHERTYPE_IP)) continue;
            struct ip_header *ip = (struct ip_header *)(rx + sizeof(*eth));
            if (ip->protocol != 17) continue;
            u32 ip_hlen = (u32)(ip->version_ihl & 0x0F) * 4;
            struct udp_header *udp = (struct udp_header *)(rx + sizeof(*eth) + ip_hlen);
            if (udp->dst_port != htons(DHCP_CLIENT_PORT)) continue;
            const u8 *body = rx + sizeof(*eth) + ip_hlen + sizeof(*udp);
            u32 body_len = n - (u32)(sizeof(*eth) + ip_hlen + sizeof(*udp));
            if (body_len < 240) continue;
            const struct dhcp_packet *reply = (const struct dhcp_packet *)body;
            if (reply->xid != htonl(xid)) continue;
            if (reply->magic_cookie != htonl(DHCP_MAGIC_COOKIE)) continue;

            u8 vlen; const u8 *v = dhcp_find_option(reply->options, body_len - 240, 53, &vlen);
            if (!v || vlen != 1 || v[0] != DHCP_MSG_OFFER) continue;

            offered_ip = htonl(reply->yiaddr);
            v = dhcp_find_option(reply->options, body_len - 240, 54, &vlen);
            server_id = (v && vlen == 4) ? ((u32)v[0] << 24 | (u32)v[1] << 16 | (u32)v[2] << 8 | v[3]) : 0;
            break;
        }
        if (!offered_ip) continue; /* no OFFER this attempt, retry */

        struct dhcp_packet req = {0};
        req.op = 1; req.htype = 1; req.hlen = 6; req.hops = 0;
        req.xid = htonl(xid);
        req.flags = htons(0x8000);
        for (int i = 0; i < 6; i++) req.chaddr[i] = our_mac[i];
        req.magic_cookie = htonl(DHCP_MAGIC_COOKIE);
        op = 0;
        req.options[op++] = 53; req.options[op++] = 1; req.options[op++] = DHCP_MSG_REQUEST;
        req.options[op++] = 50; req.options[op++] = 4; /* requested IP */
        req.options[op++] = (u8)(offered_ip >> 24); req.options[op++] = (u8)(offered_ip >> 16);
        req.options[op++] = (u8)(offered_ip >> 8);  req.options[op++] = (u8)offered_ip;
        if (server_id) {
            req.options[op++] = 54; req.options[op++] = 4;
            req.options[op++] = (u8)(server_id >> 24); req.options[op++] = (u8)(server_id >> 16);
            req.options[op++] = (u8)(server_id >> 8);  req.options[op++] = (u8)server_id;
        }
        req.options[op++] = 0xFF;
        if (!dhcp_send(&req, op)) continue;

        deadline = ticks() + DHCP_TIMEOUT_TICKS;
        while (ticks() < deadline && !net_abort) {
            NET_IDLE();
            u32 n = active_receive(rx, sizeof(rx));
            if (n < sizeof(struct eth_header) + sizeof(struct ip_header) + sizeof(struct udp_header) + 240) continue;
            struct eth_header *eth = (struct eth_header *)rx;
            if (eth->ethertype != htons(ETHERTYPE_IP)) continue;
            struct ip_header *ip = (struct ip_header *)(rx + sizeof(*eth));
            if (ip->protocol != 17) continue;
            u32 ip_hlen = (u32)(ip->version_ihl & 0x0F) * 4;
            struct udp_header *udp = (struct udp_header *)(rx + sizeof(*eth) + ip_hlen);
            if (udp->dst_port != htons(DHCP_CLIENT_PORT)) continue;
            const u8 *body = rx + sizeof(*eth) + ip_hlen + sizeof(*udp);
            u32 body_len = n - (u32)(sizeof(*eth) + ip_hlen + sizeof(*udp));
            if (body_len < 240) continue;
            const struct dhcp_packet *reply = (const struct dhcp_packet *)body;
            if (reply->xid != htonl(xid)) continue;
            if (reply->magic_cookie != htonl(DHCP_MAGIC_COOKIE)) continue;

            u8 vlen; const u8 *v = dhcp_find_option(reply->options, body_len - 240, 53, &vlen);
            if (!v || vlen != 1) continue;
            if (v[0] == DHCP_MSG_NAK) break; /* server changed its mind, retry from DISCOVER */
            if (v[0] != DHCP_MSG_ACK) continue;

            *ip_out = htonl(reply->yiaddr);
            *mask_out = 0; *gw_out = 0; *dns_out = 0;
            v = dhcp_find_option(reply->options, body_len - 240, 1, &vlen);
            if (v && vlen == 4) *mask_out = (u32)v[0] << 24 | (u32)v[1] << 16 | (u32)v[2] << 8 | v[3];
            v = dhcp_find_option(reply->options, body_len - 240, 3, &vlen);
            if (v && vlen >= 4) *gw_out = (u32)v[0] << 24 | (u32)v[1] << 16 | (u32)v[2] << 8 | v[3];
            v = dhcp_find_option(reply->options, body_len - 240, 6, &vlen);
            if (v && vlen >= 4) *dns_out = (u32)v[0] << 24 | (u32)v[1] << 16 | (u32)v[2] << 8 | v[3];
            return 1;
        }
        /* ACK never came (or a NAK did): loop around, fresh DISCOVER with a new xid */
    }
    return 0;
}

#define LOCAL_SUBNET_MASK  0xFFFFFF00u /* /24, matches SLIRP's fixed subnet shape */
#define DEFAULT_GATEWAY_IP 0x0A000202u /* 10.0.2.2, SLIRP's fixed gateway, used when DHCP never ran or never offered one */

/* Filled in by dhcp_init() below on a successful lease; 0 means "use the
   hardcoded fallback", which is exactly DEFAULT_GATEWAY_IP's job, so a
   kernel booted with nodhcp or against a network with no DHCP server
   behaves exactly as it always did. */
static u32 dhcp_gateway_ip = 0;
static u32 dhcp_dns_ip = 0;
static u32 dhcp_netmask = 0;
static u32 dhcp_lease_ip = 0;

int net_nodhcp = 0; /* set from kernel.c's cmdline parse ("nodhcp"), see net.h */

static int dhcp_state = 0; /* 0 = not yet attempted, 1 = leased, 2 = fell back */
void net_dhcp_forget(void) { NET_ENTER(); dhcp_state = 0; }   /* 6.88.0: the Pi joined another network, so the next net_init asks for a lease again */
static int net_start(u32 ip) {
#ifdef NET_NIC
    if (nic_init()) {
        nic_mac(our_mac);
        active_send = nic_send;
        active_receive = nic_recv;
    } else {
        return 0;
    }
#else
    if (rtl8139_init()) {
        rtl8139_get_mac(our_mac);
        active_send = rtl8139_send;
        active_receive = rtl8139_receive;
    } else if (ne2k_init()) {
        ne2k_get_mac(our_mac);
        active_send = ne2k_send;
        active_receive = ne2k_receive;
    } else if (e1000_init()) {   /* 21.2.0: Intel wired Ethernet, what most PCs and hypervisors offer */
        static int said;
        e1000_get_mac(our_mac);
        active_send = e1000_send;
        active_receive = e1000_receive;
        if (!said) { said = 1; serial_puts("net: e1000 card\n"); }
    } else {
        return 0;
    }
#endif

    /* net_init is called fresh from every command site (nettest, ifconfig,
       weather, web, ...), same as it always has been; DHCP itself must
       only ever run once per boot (a 3-retry broadcast negotiation on
       every single call would make each of those commands pause for
       seconds). dhcp_state remembers the outcome of the first call and
       every later call just reapplies it. */

    if (net_nodhcp) {
        if (dhcp_state == 0) { serial_puts("dhcp: skipped (nodhcp), using fixed config\n"); dhcp_state = 2; }
        our_ip = ip;
        return 1;
    }

    if (dhcp_state == 1) { our_ip = dhcp_lease_ip; return 1; }
    if (dhcp_state == 2) { our_ip = ip; return 1; }

    u32 lease_ip, mask, gw, dns;
    if (dhcp_negotiate(&lease_ip, &mask, &gw, &dns)) {
        our_ip = lease_ip;
        dhcp_lease_ip = lease_ip;
        dhcp_netmask = mask;
        dhcp_gateway_ip = gw;
        dhcp_dns_ip = dns;
        dhcp_state = 1;
        serial_puts("dhcp: lease "); serial_put_ip(lease_ip);
        serial_puts(" gw "); serial_put_ip(gw);
        serial_puts(" dns "); serial_put_ip(dns);
        serial_puts("\n");
    } else if (net_abort) {
        return 1;   /* cut short for somebody else, who may have an address by now: leave it, and the next call asks */
    } else {
        serial_puts("dhcp: no offer, falling back to fixed config "); serial_put_ip(ip); serial_puts("\n");
        our_ip = ip;
        dhcp_state = 2;
    }
    return 1;
}
/* 30.52.0: one caller at a time. The desktop's Weather and a ring-3 app both came in while the first was still asking for an
   address: two takers of the card's one receive ring put it out of step, one of them got no offer, and nothing arrived again
   (e1000-check.py failed one run in twelve, then one in two). The second now waits and finds the first one's address. A
   holder is done within its DHCP retries; past that (it was stopped in the middle) the next caller carries on. */
int net_init(u32 ip) {
#ifdef NET_NIC
    return net_start(ip);   /* the Pi's network is one task that takes turns by net_enter (arch/arm64/nettask.c) */
#else
    static int starting;
    u32 deadline = ticks() + 2 * (DHCP_RETRIES + 1) * DHCP_TIMEOUT_TICKS;
    while (__sync_lock_test_and_set(&starting, 1) && (int)(ticks() - deadline) < 0) {
#if defined(__i386__)
        __asm__ volatile ("sti; hlt");   /* the holder is another task: let it run */
#endif
    }
    int r = net_start(ip);
    __sync_lock_release(&starting);
    return r;
#endif
}

/* Hardware-agnostic single-frame send and MAC accessor, exposed so
   kernel.c's low-level "nettest"/"ifconfig" diagnostics exercise whatever
   NIC net_init actually found instead of assuming RTL8139. */
int net_send_raw(const void *data, u32 len) {
    return active_send ? active_send(data, len) : 0;
}

void net_get_mac(u8 mac_out[6]) {
    for (int i = 0; i < 6; i++) mac_out[i] = our_mac[i];
}

int arp_resolve(u32 ip, u8 mac_out[6]) {
    u8 frame[60] = {0}; /* Ethernet's minimum frame size; the header+ARP
                           payload is only 42 bytes and a short frame never
                           makes it onto the wire (found via real pcap
                           capture: rtl8139_send silently failed on this). */
    struct eth_header *eth = (struct eth_header *)frame;
    struct arp_packet *arp = (struct arp_packet *)(frame + sizeof(*eth));

    for (int i = 0; i < 6; i++) { eth->dest[i] = 0xFF; eth->src[i] = our_mac[i]; }
    eth->ethertype = htons(ETHERTYPE_ARP);

    arp->htype = htons(1);          /* Ethernet */
    arp->ptype = htons(0x0800);     /* IPv4 */
    arp->hlen = 6; arp->plen = 4;
    arp->oper = htons(1);           /* request */
    for (int i = 0; i < 6; i++) { arp->sender_mac[i] = our_mac[i]; arp->target_mac[i] = 0; }
    arp->sender_ip = htonl(our_ip);
    arp->target_ip = htonl(ip);

    if (!active_send(frame, sizeof(frame))) { net_err = NET_ERR_SEND; return 0; }

    u8 rx[1514];
    u32 deadline = ticks() + LAN_TIMEOUT_TICKS, again = ticks() + 50, gap = 100;
    while (ticks() < deadline && !net_abort) {
        if ((int)(ticks() - again) >= 0) { active_send(frame, sizeof(frame)); again = ticks() + gap; gap *= 2; }   /* 26.20.0: asked again after 0.5, 1, 2 s: one lost frame no longer ends it */
        NET_IDLE();
        u32 n = active_receive(rx, sizeof(rx));
        if (n < sizeof(struct eth_header) + sizeof(struct arp_packet)) continue;

        struct eth_header *reth = (struct eth_header *)rx;
        if (reth->ethertype != htons(ETHERTYPE_ARP)) continue;
        struct arp_packet *rarp = (struct arp_packet *)(rx + sizeof(*reth));
        if (rarp->oper != htons(2)) continue;             /* not a reply */
        if (rarp->sender_ip != htonl(ip)) continue;        /* not from who we asked */

        for (int i = 0; i < 6; i++) mac_out[i] = rarp->sender_mac[i];
        return 1;
    }
    net_err = NET_ERR_ARP_TIMEOUT;
    return 0;
}

/* arp_resolve only ever asks; nothing answered when something else asked
   "who has our_ip", which is exactly what a gateway does before it can
   deliver an inbound connection to us. Found this by testing tcp_serve_once
   against a real curl from the host through QEMU's hostfwd: the request
   never arrived, and pcap showed the gateway repeating "who-has 10.0.2.15"
   forever, we just never replied. Called from the server-side receive
   loops, not the client-side ones, since only a server needs to be findable
   by someone else first. */
static void arp_maybe_reply(const u8 *rx, u32 n) {
    if (n < sizeof(struct eth_header) + sizeof(struct arp_packet)) return;
    const struct eth_header *eth = (const struct eth_header *)rx;
    if (eth->ethertype != htons(ETHERTYPE_ARP)) return;
    const struct arp_packet *req = (const struct arp_packet *)(rx + sizeof(*eth));
    if (req->oper != htons(1)) return;              /* not a request */
    if (req->target_ip != htonl(our_ip)) return;     /* not asking about us */

    u8 frame[60] = {0};
    struct eth_header *reth = (struct eth_header *)frame;
    struct arp_packet *reply = (struct arp_packet *)(frame + sizeof(*reth));

    for (int i = 0; i < 6; i++) { reth->dest[i] = req->sender_mac[i]; reth->src[i] = our_mac[i]; }
    reth->ethertype = htons(ETHERTYPE_ARP);

    reply->htype = htons(1);
    reply->ptype = htons(0x0800);
    reply->hlen = 6; reply->plen = 4;
    reply->oper = htons(2); /* reply */
    for (int i = 0; i < 6; i++) { reply->sender_mac[i] = our_mac[i]; reply->target_mac[i] = req->sender_mac[i]; }
    reply->sender_ip = htonl(our_ip);
    reply->target_ip = req->sender_ip;

    active_send(frame, sizeof(frame));
}

/* ARP only ever answers for a host on the same physical link. A real
   internet destination isn't on QEMU SLIRP's virtual /24, ARPing it
   directly gets silence forever (found exactly this way: a real TCP
   handshake to a real internet host hung until pcap showed an ARP
   broadcast for a WAN address that nothing on the LAN could ever answer).
   The fix is the one routing rule that actually matters here: same
   subnet, ARP it directly; otherwise ARP the default gateway and hand it
   the frame, the IP header still carries the real destination, the
   gateway does the actual routing. Not a routing table, one hardcoded
   default route, which is genuinely all this scope needs. */
/* Real router/DNS accessors, for callers (e.g. a future ifconfig/nettest
   line) that want what DHCP actually handed us instead of the hardcoded
   SLIRP constants sprinkled through kernel.c; both return 0 if DHCP never
   ran or never completed. */
u32 net_get_gateway(void) { return dhcp_gateway_ip; }
u32 net_get_dns(void) { return dhcp_dns_ip; }
u32 net_get_netmask(void) { return dhcp_netmask; }
u32 net_get_ip(void) { return our_ip; }

static int resolve_next_hop(u32 dest_ip, u8 mac_out[6]) {
    NET_ENTER();
    u32 gw = dhcp_gateway_ip ? dhcp_gateway_ip : DEFAULT_GATEWAY_IP;
    u32 next_hop = ((dest_ip ^ our_ip) & LOCAL_SUBNET_MASK) ? gw : dest_ip;
    return arp_resolve(next_hop, mac_out);
}

/* Sends one UDP datagram to group (a multicast or broadcast address) and returns the first reply that comes back from
   port to src_port. Copies at most max bytes into reply and the sender's address into *from_ip; -1 when the send failed
   or nothing answered in wait_ticks. Answers ARP while it waits: the replier learned our address from the datagram, not
   from an ARP request, so it has to ask. The reply is whatever the network sent: the caller must not trust it. */
int udp_group_ask(u32 group, u16 port, u16 src_port, const void *probe, u32 len, void *reply, u32 max, u32 *from_ip, u32 wait_ticks) {
    NET_ENTER();
    net_err = NET_ERR_NONE;
    if (!active_send || !udp_broadcast_frame(our_ip, group, src_port, port, probe, len)) { net_err = NET_ERR_SEND; return -1; }
    u8 rx[1514];
    u32 deadline = ticks() + wait_ticks;
    while (ticks() < deadline && !net_abort) {
        NET_IDLE();
        u32 n = active_receive(rx, sizeof(rx));
        if (!n) continue;
        arp_maybe_reply(rx, n);
        if (n < sizeof(struct eth_header) + sizeof(struct ip_header) + sizeof(struct udp_header)) continue;
        struct eth_header *eth = (struct eth_header *)rx;
        if (eth->ethertype != htons(ETHERTYPE_IP)) continue;
        struct ip_header *ip = (struct ip_header *)(rx + sizeof(*eth));
        u32 ip_hlen = (u32)(ip->version_ihl & 0x0F) * 4;
        if (ip->protocol != 17 || ip_hlen < sizeof(struct ip_header)) continue;
        if (n < sizeof(*eth) + ip_hlen + sizeof(struct udp_header)) continue;
        if (ip->dst_ip != htonl(our_ip)) continue;
        struct udp_header *udp = (struct udp_header *)(rx + sizeof(*eth) + ip_hlen);
        if (udp->src_port != htons(port) || udp->dst_port != htons(src_port)) continue;
        u32 ulen = htons(udp->length);
        if (ulen < sizeof(*udp) || sizeof(*eth) + ip_hlen + ulen > n) continue;
        u32 got = ulen - (u32)sizeof(*udp);
        if (got > max) got = max;
        const u8 *body = rx + sizeof(*eth) + ip_hlen + sizeof(*udp);
        for (u32 i = 0; i < got; i++) ((u8 *)reply)[i] = body[i];
        *from_ip = htonl(ip->src_ip);
        return (int)got;
    }
    net_err = NET_ERR_REPLY_TIMEOUT;
    return -1;
}

int udp_send(u32 dest_ip, u16 dest_port, u16 src_port, const void *data, u32 len) {
    u8 dest_mac[6];
    if (!resolve_next_hop(dest_ip, dest_mac)) return 0;

    u8 frame[sizeof(struct eth_header) + sizeof(struct ip_header) + sizeof(struct udp_header) + 512];
    if (len > 512) return 0;

    struct eth_header *eth = (struct eth_header *)frame;
    struct ip_header  *ip  = (struct ip_header *)(frame + sizeof(*eth));
    struct udp_header *udp = (struct udp_header *)(frame + sizeof(*eth) + sizeof(*ip));
    u8 *payload = frame + sizeof(*eth) + sizeof(*ip) + sizeof(*udp);

    for (int i = 0; i < 6; i++) { eth->dest[i] = dest_mac[i]; eth->src[i] = our_mac[i]; }
    eth->ethertype = htons(ETHERTYPE_IP);

    u16 udp_len = (u16)(sizeof(*udp) + len);
    u16 ip_len  = (u16)(sizeof(*ip) + udp_len);

    ip->version_ihl = 0x45; /* IPv4, 5 words (20 bytes, no options) */
    ip->tos = 0;
    ip->total_length = htons(ip_len);
    ip->id = 0;
    ip->flags_fragment = 0;
    ip->ttl = 64;
    ip->protocol = 17; /* UDP */
    ip->checksum = 0;
    ip->src_ip = htonl(our_ip);
    ip->dst_ip = htonl(dest_ip);
    ip->checksum = checksum16(ip, sizeof(*ip));

    udp->src_port = htons(src_port);
    udp->dst_port = htons(dest_port);
    udp->length = htons(udp_len);
    udp->checksum = 0; /* optional in IPv4, 0 means "not computed" */

    const u8 *src = data;
    for (u32 i = 0; i < len; i++) payload[i] = src[i];

    u32 frame_len = sizeof(*eth) + ip_len;
    if (frame_len < 60) frame_len = 60; /* Ethernet minimum */
    return active_send(frame, frame_len);
}

#define DNS_PORT     53
#define DNS_SRC_PORT 53000

/* Writes a DNS header + single question (QTYPE A, QCLASS IN) for hostname
   into buf, returns the query's total length. */
static u32 dns_build_query(u8 *buf, const char *hostname, u16 id) {
    u16 *hdr = (u16 *)buf;
    hdr[0] = htons(id);
    hdr[1] = htons(0x0100); /* standard query, recursion desired */
    hdr[2] = htons(1);      /* QDCOUNT */
    hdr[3] = 0; hdr[4] = 0; hdr[5] = 0; /* ANCOUNT/NSCOUNT/ARCOUNT */

    u8 *p = buf + 12;
    const char *label = hostname;
    while (*label) {
        const char *dot = label;
        while (*dot && *dot != '.') dot++;
        u8 len = (u8)(dot - label);
        *p++ = len;
        for (u8 i = 0; i < len; i++) *p++ = (u8)label[i];
        label = (*dot == '.') ? dot + 1 : dot;
    }
    *p++ = 0; /* root label */
    *p++ = 0; *p++ = 1; /* QTYPE A */
    *p++ = 0; *p++ = 1; /* QCLASS IN */
    return (u32)(p - buf);
}

/* Advances past one DNS name occurrence (a real label sequence or a 2-byte
   compression pointer), returns the position right after it. */
#include "dns.h"   /* 6.48.5: the bounded reply reader */

/* v0.76.58: real bug, found root-causing "Weather shows the city but every
   other field is missing" (owner report on the real running OS with real
   networking). weather_fetch does two dns_resolve calls back to back in
   one pass, first for ip-api.com (inside geo_fetch), then for api.open-
   meteo.com -- and this function always sent the exact same hardcoded
   transaction ID (0x1234) for every single query, then accepted the
   first UDP packet on src port 53 / dst port 53000 as the answer with NO
   check that its ID (or its question name) actually matched the query
   this call just sent. A late duplicate/retransmitted answer to the
   FIRST query (real, ordinary DNS behavior under real network latency,
   which this sandbox's fast local SLIRP round trip doesn't reproduce,
   which is why tools/checks/geo-check.sh passed clean every time it was
   run here) arriving while the SECOND dns_resolve call is listening gets
   silently accepted as if it answered api.open-meteo.com, handing
   weather_fetch ip-api.com's real IP address instead. http_get then
   sends "Host: api.open-meteo.com" to ip-api.com's server, gets back
   whatever that server does with an unrecognized Host header (not a
   real Open-Meteo JSON body either way), json_current_number's search
   for "current":{ never matches, weather_fetch returns before setting
   weather_have -- while geo_city is already populated and stays that
   way from the FIRST, genuinely successful ip-api.com fetch moments
   earlier. Exactly the reported symptom: city correct, everything
   downstream of it "unknown"/unavailable.
   Real fix, the standard one (RFC 1035 section 4.1.1's whole point of
   having a query ID): a real, per-call ID (ticks()-derived, cheap and
   different enough call to call that two dns_resolve calls in the same
   weather_fetch pass never collide) and a real check that a candidate
   answer's ID matches it, continuing to wait rather than accepting a
   stray packet. tools/checks/dns-txid-check.sh proves this the same way
   appsfolder-mousescroll-check.sh already proves the wheel-byte parser:
   a small host-side program replicating this exact check, fed a real
   correct-ID answer (accepted) and a real wrong-ID answer (rejected). */
u32 net_dns_wait_ticks = WAN_TIMEOUT_TICKS;   /* a caller that can retry (the Pi clock) sets this short */
u32 net_connect_wait_ticks = WAN_TIMEOUT_TICKS;   /* the SYN-ACK wait; the Pi browser sets it short so a dead host fails in seconds */
int dns_resolve(const char *hostname, u32 dns_server_ip, u32 *ip_out) {
    u8 query[256];
    u16 txid = (u16)(ticks() & 0xFFFF); if (!txid) txid = 1;
    u32 qlen = dns_build_query(query, hostname, txid);
    net_err = NET_ERR_NONE;
    if (!udp_send(dns_server_ip, DNS_PORT, DNS_SRC_PORT, query, qlen)) { if (!net_err) net_err = NET_ERR_SEND; return 0; }

    u8 rx[1514];
    u32 deadline = ticks() + net_dns_wait_ticks, again = ticks() + 50, gap = 100;
    while (ticks() < deadline && !net_abort) {
        /* 26.20.0: the question goes again after 0.5, 1, 2 s. It went once, so one packet lost on Wi-Fi was "the name did
           not resolve" (Joshua, asking Samantha on the board, 2026-12-14). The same id: either answer will do. */
        if ((int)(ticks() - again) >= 0) { udp_send(dns_server_ip, DNS_PORT, DNS_SRC_PORT, query, qlen); again = ticks() + gap; gap *= 2; }
        NET_IDLE();
        u32 n = active_receive(rx, sizeof(rx));
        if (n < sizeof(struct eth_header) + sizeof(struct ip_header) + sizeof(struct udp_header)) continue;

        struct eth_header *eth = (struct eth_header *)rx;
        if (eth->ethertype != htons(ETHERTYPE_IP)) continue;
        struct ip_header *ip = (struct ip_header *)(rx + sizeof(*eth));
        if (ip->protocol != 17) continue; /* UDP */
        u32 ip_hlen = (u32)(ip->version_ihl & 0x0F) * 4;
        if (ip_hlen < sizeof(struct ip_header) || sizeof(*eth) + ip_hlen + sizeof(struct udp_header) > n) continue;   /* 6.48.5: the headers fit the frame */
        struct udp_header *udp = (struct udp_header *)(rx + sizeof(*eth) + ip_hlen);
        if (udp->src_port != htons(DNS_PORT) || udp->dst_port != htons(DNS_SRC_PORT)) continue;

        u32 off = sizeof(*eth) + ip_hlen + sizeof(*udp);
        int r = dns_answer(rx + off, n - off, txid, ip_out);   /* 6.48.5: every read inside the n bytes that came */
        if (r < 0) continue;   /* a stray or late answer to another query, or a broken one: keep waiting */
        if (r == 0) { net_err = NET_ERR_DNS_NXDOMAIN; return 0; }   /* NXDOMAIN or no A record, not a timeout */
        return 1;
    }
    net_err = NET_ERR_DNS_TIMEOUT;
    return 0;
}

/* 13.8.0: ICMP echo (RFC 792), so ping works. One request, then wait for its reply; a request for us that arrives during the wait
   is answered. ponytail: pings are answered only while a ping is running, an always-on receive path would answer them when idle. */
#define ICMP_HDR 8u
#define ICMP_PAY_MAX 64u
static int icmp_send(const u8 *dest_mac, u32 dest_ip, u8 ttl, u8 type, const u8 *id_seq, const u8 *pay, u32 paylen) {
    u8 frame[sizeof(struct eth_header) + sizeof(struct ip_header) + ICMP_HDR + ICMP_PAY_MAX];
    struct eth_header *eth = (struct eth_header *)frame;
    struct ip_header  *ip  = (struct ip_header *)(frame + sizeof(*eth));
    u8 *ic = frame + sizeof(*eth) + sizeof(*ip);
    for (int i = 0; i < 6; i++) { eth->dest[i] = dest_mac[i]; eth->src[i] = our_mac[i]; }
    eth->ethertype = htons(ETHERTYPE_IP);
    u16 ip_len = (u16)(sizeof(*ip) + ICMP_HDR + paylen);
    ip->version_ihl = 0x45; ip->tos = 0; ip->total_length = htons(ip_len); ip->id = 0; ip->flags_fragment = 0; ip->ttl = ttl;
    ip->protocol = 1; ip->checksum = 0; ip->src_ip = htonl(our_ip); ip->dst_ip = htonl(dest_ip);
    ip->checksum = checksum16(ip, sizeof(*ip));
    ic[0] = type; ic[1] = 0; ic[2] = ic[3] = 0;
    for (int i = 0; i < 4; i++) ic[4 + i] = id_seq[i];
    for (u32 i = 0; i < paylen; i++) ic[ICMP_HDR + i] = pay[i];
    u16 sum = checksum16(ic, ICMP_HDR + paylen);
    ic[2] = ((const u8 *)&sum)[0]; ic[3] = ((const u8 *)&sum)[1];
    u32 frame_len = sizeof(*eth) + ip_len;
    if (frame_len < 60) frame_len = 60;
    return active_send(frame, frame_len);
}
/* 30.35.0: is this ICMP error about our own echo? It quotes the IP header and the first 8 bytes of what it is about. */
static int icmp_quotes(const u8 *in, u32 len, u32 dest_ip, const u8 *id_seq) {
    if (len < sizeof(struct ip_header)) return 0;
    u32 h = (u32)(in[0] & 0x0F) * 4;
    if (h < sizeof(struct ip_header) || len < h + ICMP_HDR || in[9] != 1 || in[h] != 8) return 0;
    if (((u32)in[16] << 24 | (u32)in[17] << 16 | (u32)in[18] << 8 | in[19]) != dest_ip) return 0;
    for (int i = 0; i < 4; i++) if (in[h + 4 + i] != id_seq[i]) return 0;
    return 1;
}
#define ECHO_NO_ROUTE    (-1)   /* the frame never left: no next hop, or the card refused it */
#define ECHO_SILENT      0
#define ECHO_REPLY       1
#define ECHO_ROUTER      2      /* a router on the way dropped it, its ttl ran out there */
#define ECHO_UNREACHABLE 3
/* One echo that may pass ttl routers. With hop_ip set, a router's error about it ends the wait too, and *hop_ip is who sent it. */
static int icmp_echo(u32 dest_ip, unsigned seq, u8 ttl, u32 wait_ticks, u32 *hop_ip, u32 *rtt_ticks) {
    static const u8 pay[16] = "joshuatree ping!";
    u8 dest_mac[6], rx[1514];
    if (!resolve_next_hop(dest_ip, dest_mac)) return ECHO_NO_ROUTE;
    u8 id_seq[4] = { 0x4A, 0x54, (u8)(seq >> 8), (u8)seq };
    u32 start = ticks();
    if (!icmp_send(dest_mac, dest_ip, ttl, 8, id_seq, pay, sizeof pay)) return ECHO_NO_ROUTE;
    while (ticks() - start < wait_ticks && !net_abort) {
        NET_IDLE();
        u32 n = active_receive(rx, sizeof(rx));
        if (n < sizeof(struct eth_header) + sizeof(struct ip_header) + ICMP_HDR) continue;
        struct eth_header *eth = (struct eth_header *)rx;
        struct ip_header *ip = (struct ip_header *)(rx + sizeof(*eth));
        u32 ip_hlen = (u32)(ip->version_ihl & 0x0F) * 4, total = htons(ip->total_length);
        if (eth->ethertype != htons(ETHERTYPE_IP) || ip->protocol != 1 || ip_hlen < sizeof(struct ip_header)) continue;
        if (total < ip_hlen + ICMP_HDR || sizeof(*eth) + total > n || htonl(ip->dst_ip) != our_ip) continue;
        const u8 *ic = rx + sizeof(*eth) + ip_hlen;
        u32 paylen = total - ip_hlen - ICMP_HDR;
        if (ic[0] == 8 && paylen <= ICMP_PAY_MAX) { icmp_send(eth->src, htonl(ip->src_ip), 64, 0, ic + 4, ic + ICMP_HDR, paylen); continue; }
        if (ic[0] == 0 && htonl(ip->src_ip) == dest_ip && ic[4] == id_seq[0] && ic[5] == id_seq[1] && ic[6] == id_seq[2] && ic[7] == id_seq[3]) {
            *rtt_ticks = ticks() - start;
            if (hop_ip) *hop_ip = dest_ip;
            return ECHO_REPLY;
        }
        if (hop_ip && (ic[0] == 11 || ic[0] == 3) && icmp_quotes(ic + ICMP_HDR, paylen, dest_ip, id_seq)) {
            *rtt_ticks = ticks() - start;
            *hop_ip = htonl(ip->src_ip);
            return ic[0] == 11 ? ECHO_ROUTER : ECHO_UNREACHABLE;
        }
    }
    return ECHO_SILENT;
}
int net_ping(u32 dest_ip, unsigned seq, u32 wait_ticks, u32 *rtt_ticks) {
    return icmp_echo(dest_ip, seq, 64, wait_ticks, 0, rtt_ticks) == ECHO_REPLY;
}

/* 30.35.0: traceroute. An echo allowed past no router, then one, then two: each router that drops one says so, which names it.
   Two tries a hop, a second each. Many routers never answer, so a silent hop is only a line; five in a row end it. */
#define TRACE_HOPS   30u
#define TRACE_SILENT 5u
static void trace_num(void (*out)(const char *), u32 v) {
    char t[11]; u32 n = 10;
    t[n] = 0;
    do t[--n] = (char)('0' + v % 10); while (v /= 10);
    out(t + n);
}
void net_traceroute(u32 dest_ip, void (*out)(const char *)) {
    u32 silent = 0;
    for (u32 hop = 1; hop <= TRACE_HOPS; hop++) {
        u32 from = 0, rtt = 0; int r = ECHO_SILENT;
        for (u32 t = 0; t < 2 && r == ECHO_SILENT; t++) r = icmp_echo(dest_ip, 0x100 + hop * 2 + t, (u8)hop, 100, &from, &rtt);
        if (net_abort) { out("traceroute: stopped, the network is needed elsewhere\n"); return; }
        if (r == ECHO_NO_ROUTE) { out("traceroute: no way out, the next machine on this network did not answer\n"); return; }
        trace_num(out, hop); out("  ");
        if (r == ECHO_SILENT) {
            out("no reply\n");
            if (++silent == TRACE_SILENT) { out("traceroute: stopped, five hops in a row did not answer\n"); return; }
            continue;
        }
        silent = 0;
        for (int shift = 24; shift >= 0; shift -= 8) { trace_num(out, (from >> shift) & 0xFF); if (shift) out("."); }
        if (rtt) { out("  "); trace_num(out, rtt * 10); out(" ms\n"); } else out("  under 10 ms\n");
        if (r == ECHO_UNREACHABLE) { out("traceroute: that machine says the address cannot be reached\n"); return; }
        if (r == ECHO_REPLY) { out("traceroute: reached in "); trace_num(out, hop); out(hop == 1 ? " hop\n" : " hops\n"); return; }
    }
    out("traceroute: not reached in 30 hops\n");
}

/* ---- TCP: one connection at a time, synchronous, no retransmission or
   congestion control. Enough to do a real handshake, push one request,
   and read back a response, which is everything a raw HTTP GET needs. ---- */

struct tcp_header {
    u16 src_port, dst_port;
    u32 seq, ack;
    u8  data_offset; /* top 4 bits: header length in 32-bit words */
    u8  flags;
    u16 window;
    u16 checksum;
    u16 urgent;
} __attribute__((packed));

#define TCP_FIN 0x01
#define TCP_SYN 0x02
#define TCP_RST 0x04
#define TCP_PSH 0x08
#define TCP_ACK 0x10

#define TCP_MAX_PAYLOAD 536

static u16 tcp_adv_win = 8192;   /* 21.1.0: the window this segment offers; the stream offers what its ring has free */
static int tcp_send_segment(u32 dest_ip, const u8 dest_mac[6], u16 local_port, u16 remote_port,
                             u32 seq, u32 ack, u8 flags, const void *payload, u32 paylen) {
    if (paylen > TCP_MAX_PAYLOAD) return 0;
    u32 opt = (flags & TCP_SYN) ? 4 : 0;   /* 21.1.0: a SYN says our MSS, 1460, so the peer sends full frames */
    u8 frame[sizeof(struct eth_header) + sizeof(struct ip_header) + sizeof(struct tcp_header) + 4 + TCP_MAX_PAYLOAD];
    struct eth_header *eth = (struct eth_header *)frame;
    struct ip_header  *ip  = (struct ip_header *)(frame + sizeof(*eth));
    struct tcp_header *tcp = (struct tcp_header *)(frame + sizeof(*eth) + sizeof(*ip));
    u8 *pl = frame + sizeof(*eth) + sizeof(*ip) + sizeof(*tcp) + opt;

    for (int i = 0; i < 6; i++) { eth->dest[i] = dest_mac[i]; eth->src[i] = our_mac[i]; }
    eth->ethertype = htons(ETHERTYPE_IP);

    u16 tcp_len = (u16)(sizeof(*tcp) + opt + paylen);
    u16 ip_len  = (u16)(sizeof(*ip) + tcp_len);

    ip->version_ihl = 0x45;
    ip->tos = 0;
    ip->total_length = htons(ip_len);
    ip->id = 0;
    ip->flags_fragment = 0;
    ip->ttl = 64;
    ip->protocol = 6; /* TCP */
    ip->checksum = 0;
    ip->src_ip = htonl(our_ip);
    ip->dst_ip = htonl(dest_ip);
    ip->checksum = checksum16(ip, sizeof(*ip));

    tcp->src_port = htons(local_port);
    tcp->dst_port = htons(remote_port);
    tcp->seq = htonl(seq);
    tcp->ack = htonl(ack);
    tcp->data_offset = (u8)((5 + opt / 4) << 4); /* 5 words = 20 bytes, and the MSS option on a SYN */
    tcp->flags = flags;
    tcp->window = htons(tcp_adv_win);
    if (opt) { u8 *o = (u8 *)tcp + sizeof(*tcp); o[0] = 2; o[1] = 4; o[2] = 1460 >> 8; o[3] = 1460 & 0xFF; }
    tcp->checksum = 0;
    tcp->urgent = 0;

    const u8 *psrc = payload;
    for (u32 i = 0; i < paylen; i++) pl[i] = psrc[i];

    /* TCP checksum covers a pseudo-header (src/dst IP, zero, protocol, TCP
       length) plus the TCP header and payload, none of which are contiguous
       with the pseudo-header in the real frame, so it's built separately. */
    u8 csum_buf[12 + sizeof(struct tcp_header) + 4 + TCP_MAX_PAYLOAD];
    *(u32 *)(csum_buf + 0) = htonl(our_ip);
    *(u32 *)(csum_buf + 4) = htonl(dest_ip);
    csum_buf[8] = 0;
    csum_buf[9] = 6; /* protocol TCP */
    *(u16 *)(csum_buf + 10) = htons(tcp_len);
    const u8 *tcp_bytes = (const u8 *)tcp;
    for (u32 i = 0; i < tcp_len; i++) csum_buf[12 + i] = tcp_bytes[i];
    tcp->checksum = checksum16(csum_buf, 12 + tcp_len);

    u32 frame_len = sizeof(*eth) + ip_len;
    if (frame_len < 60) frame_len = 60;
    return active_send(frame, frame_len);
}

/* Checks one already-received frame against an expected TCP connection;
   fills out_tcp/out_payload/out_paylen and returns 1 on a match. */
static int tcp_match(u32 dest_ip, u16 local_port, u16 remote_port, u8 *rx, u32 n,
                      struct tcp_header **out_tcp, u8 **out_payload, u32 *out_paylen) {
    if (n < sizeof(struct eth_header) + sizeof(struct ip_header) + sizeof(struct tcp_header)) return 0;
    struct eth_header *eth = (struct eth_header *)rx;
    if (eth->ethertype != htons(ETHERTYPE_IP)) return 0;
    struct ip_header *ip = (struct ip_header *)(rx + sizeof(*eth));
    if (ip->protocol != 6) return 0;
    if (ip->src_ip != htonl(dest_ip)) return 0;
    u32 ip_hlen = (u32)(ip->version_ihl & 0x0F) * 4;
    struct tcp_header *tcp = (struct tcp_header *)((u8 *)ip + ip_hlen);
    if (tcp->src_port != htons(remote_port) || tcp->dst_port != htons(local_port)) return 0;
    u32 tcp_hlen = (u32)((tcp->data_offset >> 4) & 0xF) * 4;
    u16 ip_total = htons(ip->total_length);
    if (ip_total < ip_hlen + tcp_hlen) return 0; /* malformed/truncated, ignore */
    /* Real bug, found by tracing what a hostile/corrupt remote peer could
       put in ip->total_length: this field is entirely attacker-controlled
       and nothing above checked it against n, the actual number of bytes
       rtl8139_receive put in rx. A peer claiming ip_total=1500 in a 60-byte
       frame used to sail through: out_paylen came out ~1440 bytes too
       large, and every caller (tcp_get, tcp_probe_port, tcp_serve_once)
       trusted it, copying that many bytes starting at out_payload into the
       caller's response buffer, reading far past the real rx[1514] frame
       and into whatever stack memory happened to sit after it (a real
       out-of-bounds read, and a real uninitialized-stack-memory disclosure
       into the copied response on top of that). Reject any frame whose own
       header claims more bytes than actually arrived, the one check that
       makes every existing bound below it (out_payload/out_paylen) trustworthy. */
    if ((u32)sizeof(struct eth_header) + ip_total > n) return 0;

    *out_tcp = tcp;
    *out_payload = (u8 *)tcp + tcp_hlen;
    *out_paylen = ip_total - ip_hlen - tcp_hlen;
    return 1;
}

int tcp_match_selftest(void) {
    u8 rx[64] = {0};
    u32 n = sizeof(struct eth_header) + sizeof(struct ip_header) + sizeof(struct tcp_header); /* 54: the real, honest frame size */

    struct eth_header *eth = (struct eth_header *)rx;
    struct ip_header  *ip  = (struct ip_header *)(rx + sizeof(*eth));
    struct tcp_header *tcp = (struct tcp_header *)(rx + sizeof(*eth) + sizeof(*ip));
    eth->ethertype = htons(ETHERTYPE_IP);
    ip->version_ihl = 0x45;
    ip->protocol = 6;
    ip->src_ip = htonl(0x0A000202u);
    ip->total_length = htons((u16)(sizeof(*ip) + sizeof(*tcp))); /* honest: matches what n actually carries */
    tcp->src_port = htons(80);
    tcp->dst_port = htons(44000);
    tcp->data_offset = 5 << 4;

    struct tcp_header *out_tcp; u8 *out_payload; u32 out_paylen;
    if (!tcp_match(0x0A000202u, 44000, 80, rx, n, &out_tcp, &out_payload, &out_paylen)) return 0; /* the honest frame must still be accepted */
    if (out_paylen != 0) return 0;

    /* Same physical bytes (n unchanged, still 54 real bytes received), but
       the header now lies and claims 1500 bytes of IP payload. Before the
       fix, tcp_match trusted ip->total_length outright and handed back
       out_paylen ~= 1460, which every caller then copied from out_payload,
       reading ~1460 bytes past this 64-byte rx buffer. */
    ip->total_length = htons(1500);
    if (tcp_match(0x0A000202u, 44000, 80, rx, n, &out_tcp, &out_payload, &out_paylen)) return 0; /* must now be rejected */

    return 1;
}

/* v30: a real TCP connect-scan primitive, kept separate from tcp_get
   rather than bolted onto it, since a scanner needs a short per-port
   timeout (a closed/filtered port must not cost tcp_get's ~20-50s
   WAN_TIMEOUT_TICKS wait) and never sends a request or reads a response,
   just classifies the SYN's answer. Returns 1 open (SYN-ACK seen, answered
   with RST instead of completing a real handshake, this is a scan, not a
   connection anyone needs to keep), 0 closed (a real RST came back), -1
   filtered/unreachable (timeout, no answer at all, the honest third state
   nmap itself reports, not something to collapse into "closed"). */
#define SCAN_TIMEOUT_TICKS 60 /* ~600ms, plenty for a real reply on a local/SLIRP network, fast enough to scan a real port list */
int tcp_probe_port(u32 dest_ip, u16 dest_port) {
    u8 dest_mac[6];
    if (!resolve_next_hop(dest_ip, dest_mac)) return -1;

    u16 local_port = 44100;
    u32 our_seq = 0x2000;
    if (!tcp_send_segment(dest_ip, dest_mac, local_port, dest_port, our_seq, 0, TCP_SYN, 0, 0)) return -1;
    our_seq++;

    u8 rx[1514];
    struct tcp_header *tcp;
    u8 *payload; u32 paylen;
    u32 deadline = ticks() + SCAN_TIMEOUT_TICKS;
    while (ticks() < deadline && !net_abort) {
        NET_IDLE();
        u32 n = active_receive(rx, sizeof(rx));
        if (n == 0) continue;
        if (!tcp_match(dest_ip, local_port, dest_port, rx, n, &tcp, &payload, &paylen)) continue;
        if (tcp->flags & TCP_RST) return 0; /* closed: the target itself said so */
        if ((tcp->flags & (TCP_SYN | TCP_ACK)) == (TCP_SYN | TCP_ACK)) {
            u32 their_seq = htonl(tcp->seq) + 1;
            tcp_send_segment(dest_ip, dest_mac, local_port, dest_port, our_seq, their_seq, TCP_RST, 0, 0); /* abort cleanly, this was only ever a probe */
            return 1; /* open */
        }
    }
    return -1; /* filtered/unreachable: nothing answered in time */
}

/* 30.38.0: `netscan`, one copy for the PC's text shell and the Pi's Terminal. A short fixed list of well-known ports, one
   line each. The next hop is asked for first, so an address nobody holds costs one ARP wait and not one a port. */
void net_portscan(u32 dest_ip, void (*out)(const char *)) {
    static const u16 ports[] = { 21, 22, 23, 25, 80, 443, 3306, 8080 };
    const u32 count = sizeof ports / sizeof ports[0];
    u8 mac[6]; u32 open = 0;
    int found = resolve_next_hop(dest_ip, mac);
    for (u32 i = 0; found && i < count && !net_abort; i++) {
        int r = tcp_probe_port(dest_ip, ports[i]);
        if (net_abort) break;
        out("port "); trace_num(out, ports[i]);
        out(r == 1 ? ": open\n" : r == 0 ? ": closed\n" : ": no answer\n");
        if (r == 1) open++;
    }
    if (net_abort) { out("netscan: stopped, the network is needed elsewhere\n"); return; }
    if (!found) { out("netscan: no way to reach that address\n"); return; }
    out("netscan: "); trace_num(out, count); out(" ports tried, "); trace_num(out, open); out(" open\n");
}

/* 30.40.0: `capture`, the packets that reach this machine, a line each: the kind, who from, who to. Only the headers are read
   out, never what a packet carries. The card is not put in promiscuous mode, so it is our own traffic and broadcasts.
   It takes frames off the card, so it must not run while somebody else is waiting on the network. */
#define CAPTURE_MAX   20u
#define CAPTURE_TICKS 1000u   /* ten seconds */
static void cap_addr(void (*out)(const char *), const u8 *a, const u8 *port) {   /* a.b.c.d, and :port when there is one */
    for (int i = 0; i < 4; i++) { if (i) out("."); trace_num(out, a[i]); }
    if (port) { out(":"); trace_num(out, (u32)port[0] << 8 | port[1]); }
}
/* One frame as a line, 0 when it is neither ARP nor IPv4 or is cut short. Every read is inside the n bytes that came. */
static int cap_line(const u8 *f, u32 n, void (*out)(const char *)) {
    if (n < 14 + 20 || f[12] != 8) return 0;
    if (f[13] == 6) {   /* ARP: who asks for whom, or who answers */
        if (n < 14 + sizeof(struct arp_packet) || f[20] != 0 || (f[21] != 1 && f[21] != 2)) return 0;
        out("arp   "); cap_addr(out, f + 28, 0);
        out(f[21] == 1 ? " asks for " : " answers "); cap_addr(out, f + 38, 0);
        out("\n"); return 1;
    }
    u32 h = (u32)(f[14] & 0x0F) * 4;
    if (f[13] != 0 || (f[14] >> 4) != 4 || h < 20 || n < 14 + h) return 0;
    const u8 *p = f + 14 + h;
    u8 proto = f[23];
    int later = (f[20] & 0x1F) || f[21];   /* a later piece of a split packet carries no ports */
    const u8 *ports = (proto == 6 || proto == 17) && !later && n >= 14 + h + 4 ? p : 0;
    out(proto == 1 ? "icmp  " : proto == 6 ? "tcp   " : proto == 17 ? "udp   " : "ip    ");
    cap_addr(out, f + 26, ports); out(" to "); cap_addr(out, f + 30, ports ? ports + 2 : 0);
    out("\n"); return 1;
}
void net_capture(void (*out)(const char *)) {
    u8 rx[1514]; u32 seen = 0, start = ticks();
    NET_ENTER();
    out("capture: listening for 10 seconds\n");
    while (seen < CAPTURE_MAX && ticks() - start < CAPTURE_TICKS && !net_abort) {
        NET_IDLE();
        u32 n = active_receive(rx, sizeof(rx));
        if (!n) continue;
        arp_maybe_reply(rx, n);   /* or the others stop finding us while we listen */
        if (cap_line(rx, n, out)) seen++;
    }
    if (net_abort) { out("capture: stopped, the network is needed elsewhere\n"); return; }
    out("capture: "); trace_num(out, seen); out(seen == 1 ? " packet\n" : " packets\n");
}

int tcp_get(u32 dest_ip, u16 dest_port, const void *request, u32 request_len,
            void *response, u32 response_maxlen) {
    return tcp_get_timeout(dest_ip, dest_port, request, request_len, response, response_maxlen, 0);
}

int tcp_get_timeout(u32 dest_ip, u16 dest_port, const void *request, u32 request_len,
                    void *response, u32 response_maxlen, u32 reply_timeout_ticks) {
    /* v85 (chat history / larger request buffers): this used to reject
       any request over one TCP_MAX_PAYLOAD (536-byte) segment outright,
       a real hard wall found by tracing the actual send path rather than
       assuming a bigger caller-side buffer was enough on its own (see
       http.c's http_post comment). No fragmentation/reassembly (no IP
       fragmentation used here, this is TCP segmentation) existed to send
       a request bigger than one segment. Fixed the honest way, minimal
       and bounded: send() now loops, one TCP_MAX_PAYLOAD-sized segment
       per iteration, no window/congestion logic needed since this is a
       synchronous push-then-wait-for-ack per segment, same shape the
       existing single-segment call already had, just repeated. */
    u8 dest_mac[6];
    net_err = NET_ERR_NONE;
    if (!resolve_next_hop(dest_ip, dest_mac)) return -1;

    /* v75: a fresh local port per connection. A fixed 44000 was fine while
       every caller spoke to a different host once per boot (ip-api, then
       Open-Meteo); the map wallpaper opens four back-to-back connections
       to the same server, and the fourth SYN on an identical 4-tuple hit
       one SLIRP still held half-closed (this side sends its FIN and
       never waits for the final ACK, by design), reproducibly failing
       on tile 3 of 4 (`wallerr=http 3`). Ephemeral range, wraps. */
    static u16 next_port = 44000;
    u16 local_port = next_port++;
    if (next_port >= 60000) next_port = 44000;
    u32 our_seq = 0x1000 + ((u32)local_port << 8); /* toy ISN, varied per connection so a stale segment from the last one can't match */
    u32 their_seq = 0;

    if (!tcp_send_segment(dest_ip, dest_mac, local_port, dest_port, our_seq, 0, TCP_SYN, 0, 0)) { net_err = NET_ERR_SEND; return -1; }
    our_seq++;

    u8 rx[1514];
    struct tcp_header *tcp;
    u8 *payload;
    u32 paylen;
    int got_synack = 0;
    u32 synack_deadline = ticks() + net_connect_wait_ticks;
    while (ticks() < synack_deadline && !net_abort && !got_synack) {
        NET_IDLE();
        u32 n = active_receive(rx, sizeof(rx));
        if (n == 0) continue;
        if (!tcp_match(dest_ip, local_port, dest_port, rx, n, &tcp, &payload, &paylen)) continue;
        /* A refused connection answers the SYN with an RST: fail now, not after the 20 s SYN-ACK wait
           (a dead facehost used to cost a full timeout per frame, and held the one connection that
           whole time against every other fetch). */
        if (tcp->flags & TCP_RST) { net_err = NET_ERR_CONNECT_TIMEOUT; return -1; }
        if ((tcp->flags & (TCP_SYN | TCP_ACK)) == (TCP_SYN | TCP_ACK) && htonl(tcp->ack) == our_seq) {
            their_seq = htonl(tcp->seq) + 1;
            got_synack = 1;
        }
    }
    if (!got_synack) { net_err = NET_ERR_CONNECT_TIMEOUT; return -1; }

    tcp_send_segment(dest_ip, dest_mac, local_port, dest_port, our_seq, their_seq, TCP_ACK, 0, 0);
    /* Chunked, back-to-back, no per-chunk ACK wait: this is a local
       QEMU/SLIRP virtual link (loopback-shaped, no real WAN loss), the
       same assumption the rest of this file already makes by having no
       retransmission anywhere. Each chunk gets the correct running
       sequence number so the server's own reassembly (real TCP, on the
       Ollama/host side) puts the bytes back in order regardless. */
    {
        const u8 *req_bytes = (const u8 *)request;
        u32 sent = 0;
        while (sent < request_len) {
            u32 chunk = request_len - sent;
            if (chunk > TCP_MAX_PAYLOAD) chunk = TCP_MAX_PAYLOAD;
            u8 flags = (sent + chunk >= request_len) ? (TCP_PSH | TCP_ACK) : TCP_ACK;
            tcp_send_segment(dest_ip, dest_mac, local_port, dest_port, our_seq, their_seq, flags, req_bytes + sent, chunk);
            our_seq += chunk;
            sent += chunk;
        }
    }

    u32 total = 0;
    int got_fin = 0;
    u32 data_deadline = ticks() + (reply_timeout_ticks ? reply_timeout_ticks : SLOW_REPLY_TIMEOUT_TICKS);
    while (ticks() < data_deadline && !net_abort && !got_fin && total < response_maxlen) {
        NET_IDLE();
        u32 n = active_receive(rx, sizeof(rx));
        if (n == 0) continue;
        if (!tcp_match(dest_ip, local_port, dest_port, rx, n, &tcp, &payload, &paylen)) continue;
        u32 seg_seq = htonl(tcp->seq);
        if (seg_seq != their_seq) {   /* out of order or a duplicate; no reassembly, just drop it */
            /* 13.9.5: a segment from past a hole gets the ACK for the hole again, so the server's fast retransmit
               fills it now, not after its timer. Wi-Fi loses frames; the old silent drop cost a second or more each. */
            if ((int)(seg_seq - their_seq) > 0 && paylen) tcp_send_segment(dest_ip, dest_mac, local_port, dest_port, our_seq, their_seq, TCP_ACK, 0, 0);
            continue;
        }

        if (paylen > 0) {
            /* 13.9.5: the deadline is for silence, not for the whole reply. A 2 MB file over the Pi's Wi-Fi takes
               longer than the browser's 8 seconds, and used to be cut wherever the clock ran out. */
            data_deadline = ticks() + (reply_timeout_ticks ? reply_timeout_ticks : SLOW_REPLY_TIMEOUT_TICKS);
            u32 copy = paylen;
            if (total + copy > response_maxlen) copy = response_maxlen - total;
            u8 *dst = (u8 *)response + total;
            for (u32 i = 0; i < copy; i++) dst[i] = payload[i];
            total += copy;
            their_seq += paylen;
            tcp_send_segment(dest_ip, dest_mac, local_port, dest_port, our_seq, their_seq, TCP_ACK, 0, 0);
            if (net_progress) net_progress(response, total);
        }
        if (tcp->flags & TCP_FIN) {
            their_seq += 1;
            tcp_send_segment(dest_ip, dest_mac, local_port, dest_port, our_seq, their_seq, TCP_ACK, 0, 0);
            got_fin = 1;
        }
    }

    /* ponytail: best-effort close, don't wait for the final ACK back. A
       one-shot GET doesn't need a clean TIME_WAIT, the server tears its
       side down regardless once it sees this FIN. */
    tcp_send_segment(dest_ip, dest_mac, local_port, dest_port, our_seq, their_seq, TCP_FIN | TCP_ACK, 0, 0);

    /* Ran out the clock with no FIN and nothing (or not everything) read:
       a real timeout, not an empty reply. Callers still get the bytes. */
    if (!got_fin && total < response_maxlen) net_err = NET_ERR_REPLY_TIMEOUT;
    return (int)total;
}

/* ---- A TCP stream (2.31): the one shape tcp_get cannot do, a connection that stays open while both ends take turns.
   TLS needs it (arch/arm64/tls.c: hello, reply, keys, reply, then the request). One connection at a time.
   21.1.0, a network you can lean on: it survives a lossy link. What we send stays in a ring until it is acknowledged,
   and goes again when no ACK comes within the retransmission timeout (doubling to 6 s) or after three duplicate ACKs;
   the SYN goes again too. What arrives past a hole waits in the receive ring (a bit per byte says which are in) until
   the hole is filled, and every segment is answered with the cumulative ACK, so the peer's fast retransmit fills it.
   The ring is the window we offer: 64 KiB on the Pi, 8 KiB on the i386 build, whose image has less room.
   tools/checks/arm64-lossy-check.py sends a download through a link that drops 5% of the segments. ---- */
#ifdef NET_NIC
#define ST_RING 65536u
#else
#define ST_RING 8192u
#endif
#define ST_SRING 16384u                 /* sent and not yet acknowledged */
#define ST_RTO_MIN 30u                  /* ticks: 300 ms */
#define ST_RTO_MAX 600u                 /* 6 s */
static struct {
    u32 ip; u16 lport, rport; u8 mac[6]; int open, fin;
    u32 snd_una, snd_nxt;              /* our bytes: acknowledged up to snd_una, sent up to snd_nxt */
    u32 rcv_nxt, rd;                   /* theirs: in order up to rcv_nxt, read by the caller up to rd */
    u32 fin_seq; int fin_seen;         /* where their FIN sits, once one came (maybe past a hole) */
    u32 rto, rto_at, dup, last_ack; u32 ooo;   /* the timer, duplicate ACKs, bytes waiting past a hole */
    u32 heard;                         /* ticks when the peer last sent anything (21.2.0 keep-alive) */
    u8 rx[1514];
    u8 ring[ST_RING], have[ST_RING / 8], sring[ST_SRING];
} st;
static u16 st_window(void) { u32 used = st.rcv_nxt - st.rd, w = ST_RING - 1 - used; return (u16)(w > 65535 ? 65535 : w); }
static int st_send(u32 seq, u8 flags, const void *p, u32 n) {
    tcp_adv_win = st_window();
    int ok = tcp_send_segment(st.ip, st.mac, st.lport, st.rport, seq, st.rcv_nxt, flags, p, n);
    tcp_adv_win = 8192;
    return ok;
}
static void st_ack(void) { st_send(st.snd_nxt, TCP_ACK, 0, 0); }
static void st_resend(void) {   /* go back to snd_una: one segment, the oldest; the ACK it brings says what is next */
    u32 n = st.snd_nxt - st.snd_una;
    if (!n) return;
    if (n > TCP_MAX_PAYLOAD) n = TCP_MAX_PAYLOAD;
    u8 seg[TCP_MAX_PAYLOAD];
    for (u32 i = 0; i < n; i++) seg[i] = st.sring[(st.snd_una + i) % ST_SRING];
    st_send(st.snd_una, TCP_PSH | TCP_ACK, seg, n);
}
static void st_timer(void) {   /* the retransmission timer, run from every wait */
    if (st.snd_nxt == st.snd_una || (int)(ticks() - st.rto_at) < 0) return;
    st_resend();
    st.rto = st.rto * 2 > ST_RTO_MAX ? ST_RTO_MAX : st.rto * 2;
    st.rto_at = ticks() + st.rto;
}
static void st_input(struct tcp_header *tcp, u8 *payload, u32 paylen) {   /* one segment of this connection */
    st.heard = ticks();
    if (tcp->flags & TCP_RST) { st.fin = 1; st.fin_seen = 1; st.fin_seq = st.rcv_nxt; return; }
    if (tcp->flags & TCP_ACK) {   /* what of ours it has */
        u32 a = htonl(tcp->ack);
        if ((int)(a - st.snd_una) > 0 && (int)(a - st.snd_nxt) <= 0) {
            st.snd_una = a; st.dup = 0; st.rto = ST_RTO_MIN; st.rto_at = ticks() + st.rto;
        } else if (a == st.snd_una && st.snd_nxt != st.snd_una && !paylen && ++st.dup == 3) st_resend();   /* fast retransmit */
    }
    u32 seg = htonl(tcp->seq);
    if (paylen) {
        int off = (int)(seg - st.rcv_nxt);
        if (off == 0 && !st.ooo) {   /* the common case: next in line, nothing waiting past a hole */
            u32 room = ST_RING - 1 - (st.rcv_nxt - st.rd), c = paylen < room ? paylen : room;
            for (u32 i = 0; i < c; i++) st.ring[(st.rcv_nxt + i) % ST_RING] = payload[i];
            st.rcv_nxt += c;
        } else {   /* past a hole, or filling one: byte by byte into the ring, then take what is now in line */
            for (u32 i = 0; i < paylen; i++) {
                u32 q = seg + i;
                if ((int)(q - st.rcv_nxt) < 0 || q - st.rd >= ST_RING - 1) continue;   /* old, or past the window */
                u32 k = q % ST_RING;
                if (!(st.have[k / 8] >> (k % 8) & 1)) { st.ring[k] = payload[i]; st.have[k / 8] |= (u8)(1u << (k % 8)); st.ooo++; }
            }
            for (;;) {
                u32 k = st.rcv_nxt % ST_RING;
                if (!(st.have[k / 8] >> (k % 8) & 1)) break;
                st.have[k / 8] &= (u8)~(1u << (k % 8)); st.ooo--; st.rcv_nxt++;
            }
        }
    }
    if (tcp->flags & TCP_FIN) { st.fin_seen = 1; st.fin_seq = seg + paylen; }
    if (st.fin_seen && !st.fin && st.rcv_nxt == st.fin_seq) { st.rcv_nxt++; st.fin = 1; }
    if (paylen || (tcp->flags & TCP_FIN)) st_ack();   /* in line or not: the cumulative ACK, so a hole is seen at once */
}
static int st_poll(void) {   /* one frame of this connection handled: 1, else 0 */
    struct tcp_header *tcp; u8 *payload; u32 paylen;
    NET_IDLE();
    st_timer();
    u32 n = active_receive(st.rx, sizeof st.rx);
    if (!n || !tcp_match(st.ip, st.lport, st.rport, st.rx, n, &tcp, &payload, &paylen)) return 0;
    st_input(tcp, payload, paylen);
    return 1;
}
int tcp_open(u32 dest_ip, u16 dest_port) {
    static u16 next_port = 46000;
    net_err = NET_ERR_NONE; st.open = 0;
    if (!resolve_next_hop(dest_ip, st.mac)) return 0;
    st.ip = dest_ip; st.rport = dest_port; st.lport = next_port++; if (next_port >= 60000) next_port = 46000;
    u32 iss = 0x3000 + ((u32)st.lport << 8) + ticks();
    st.fin = st.fin_seen = 0; st.dup = 0; st.ooo = 0;
    for (u32 i = 0; i < sizeof st.have; i++) st.have[i] = 0;
    struct tcp_header *tcp; u8 *payload; u32 paylen;
    u32 deadline = ticks() + net_connect_wait_ticks, wait = 100, again = 0;
    while ((int)(ticks() - deadline) < 0 && !net_abort) {
        if ((int)(ticks() - again) >= 0) {   /* 21.1.0: the SYN again after 1 s, 2 s, 4 s: a lost one no longer ends it */
            tcp_adv_win = (u16)(ST_RING - 1 > 65535 ? 65535 : ST_RING - 1);
            int ok = tcp_send_segment(st.ip, st.mac, st.lport, st.rport, iss, 0, TCP_SYN, 0, 0);
            tcp_adv_win = 8192;
            if (!ok) { net_err = NET_ERR_SEND; return 0; }
            again = ticks() + wait; wait *= 2;
        }
        NET_IDLE();
        u32 n = active_receive(st.rx, sizeof st.rx);
        if (!n || !tcp_match(st.ip, st.lport, st.rport, st.rx, n, &tcp, &payload, &paylen)) continue;
        if (tcp->flags & TCP_RST) break;
        if ((tcp->flags & (TCP_SYN | TCP_ACK)) == (TCP_SYN | TCP_ACK) && htonl(tcp->ack) == iss + 1) {
            st.snd_una = st.snd_nxt = iss + 1;
            st.rcv_nxt = st.rd = htonl(tcp->seq) + 1;
            st.rto = ST_RTO_MIN; st.rto_at = ticks() + st.rto; st.heard = ticks();
            st.open = 1;
            st_ack();
            return 1;
        }
    }
    net_err = NET_ERR_CONNECT_TIMEOUT;
    return 0;
}
int tcp_write(const void *data, u32 len) {
    NET_ENTER();
    if (!st.open) return 0;
    const u8 *p = data; u32 sent = 0, deadline = ticks() + net_connect_wait_ticks * 3;
    while (sent < len) {
        u32 chunk = len - sent; if (chunk > TCP_MAX_PAYLOAD) chunk = TCP_MAX_PAYLOAD;
        if (st.snd_nxt - st.snd_una + chunk > ST_SRING) {   /* the ring is full: wait for ACKs, resending as the timer says */
            if ((int)(ticks() - deadline) >= 0 || st.fin || net_abort) { net_err = NET_ERR_REPLY_TIMEOUT; return 0; }
            st_poll();
            continue;
        }
        for (u32 i = 0; i < chunk; i++) st.sring[(st.snd_nxt + i) % ST_SRING] = p[sent + i];
        u8 flags = sent + chunk >= len ? (TCP_PSH | TCP_ACK) : TCP_ACK;
        if (st.snd_nxt == st.snd_una) st.rto_at = ticks() + st.rto;   /* the timer starts with the first unacknowledged byte */
        if (!st_send(st.snd_nxt, flags, p + sent, chunk)) { net_err = NET_ERR_SEND; return 0; }
        st.snd_nxt += chunk; sent += chunk;
        while (st_poll()) {}   /* ACKs that are already here */
    }
    return 1;
}
/* Bytes read, 0 once the other end closed, -1 when nothing arrived before the deadline. */
int tcp_read(void *buf, u32 max, u32 timeout_ticks) {
    NET_ENTER();
    if (!st.open) return 0;
    u8 *out = buf;
    u32 deadline = ticks() + timeout_ticks;
    while (st.rd == (st.fin ? st.fin_seq : st.rcv_nxt)) {   /* nothing in line to hand over yet (a FIN's sequence number is not data) */
        if (st.fin) return 0;
        if ((int)(ticks() - deadline) >= 0 || net_abort) { net_err = NET_ERR_REPLY_TIMEOUT; return -1; }
        if (st_poll()) deadline = ticks() + timeout_ticks;   /* the deadline is for silence, not for the whole reply */
    }
    u16 before = st_window();
    u32 avail = (st.fin ? st.fin_seq : st.rcv_nxt) - st.rd, c = avail < max ? avail : max;
    for (u32 i = 0; i < c; i++) out[i] = st.ring[(st.rd + i) % ST_RING];
    st.rd += c;
    if (before < ST_RING / 4 && st_window() >= ST_RING / 4) st_ack();   /* the window opened again: say so */
    return (int)c;
}
/* 21.2.0 keep-alive: is the open stream's peer still there? 0 once it closed (FIN or RST, even unread); 1 when it spoke
   in the last 5 s; else a probe (an empty segment one below what we sent, which any live TCP answers with an ACK), twice,
   wait_ticks each. A connection kept for the next question (tls.c's tls_ask) asks this first, so a peer that went away
   costs a probe rather than a whole reply timeout. */
int tcp_alive(u32 wait_ticks) {
    NET_ENTER();
    if (!st.open) return 0;
    while (st_poll()) {}
    if (st.fin_seen) return 0;
    if (ticks() - st.heard < 500) return 1;
    u32 before = st.heard;
    for (int probe = 0; probe < 2; probe++) {
        st_send(st.snd_nxt - 1, TCP_ACK, 0, 0);
        u32 t0 = ticks();
        while (ticks() - t0 < wait_ticks && !net_abort) {
            if (!st_poll()) continue;
            if (st.fin_seen) return 0;
            if (st.heard != before) { serial_puts("tcp: keep-alive answered\n"); return 1; }
        }
    }
    serial_puts("tcp: keep-alive unanswered\n");
    return 0;
}
unsigned tcp_stream_port(void) { return st.open ? st.lport : 0; }   /* 8.5.0: which stream is open, so an app can tell its socket was taken */
void tcp_close(void) {
    NET_ENTER();
    if (!st.open) return;
    st_send(st.snd_nxt, TCP_FIN | TCP_ACK, 0, 0);   /* best effort, like tcp_get */
    st.open = 0;
}

/* ---- TCP server side: one connection at a time, passive open. Waits for
   a SYN on port, handshakes, discards whatever request comes in (there's
   only one thing to serve), sends response, closes. The client's MAC
   comes straight off the SYN frame's own Ethernet header, no ARP needed,
   this kernel already has the one piece of information ARP exists to
   provide. ---- */
int tcp_serve_once(u16 port, const void *response, u32 response_len) {
    u8 rx[1514];
    u32 client_ip = 0;
    u16 client_port = 0;
    u8 client_mac[6];
    u32 their_seq = 0;

    int got_syn = 0;
    u32 syn_deadline = ticks() + SERVE_TIMEOUT_TICKS;
    while (ticks() < syn_deadline && !got_syn) {
        u32 n = active_receive(rx, sizeof(rx));
        if (n == 0) continue;
        arp_maybe_reply(rx, n); /* the gateway can't deliver anything to us until it knows our MAC */
        if (n < sizeof(struct eth_header) + sizeof(struct ip_header) + sizeof(struct tcp_header)) continue;

        struct eth_header *eth = (struct eth_header *)rx;
        if (eth->ethertype != htons(ETHERTYPE_IP)) continue;
        struct ip_header *ip = (struct ip_header *)(rx + sizeof(*eth));
        if (ip->protocol != 6) continue;
        u32 ip_hlen = (u32)(ip->version_ihl & 0x0F) * 4;
        struct tcp_header *tcp = (struct tcp_header *)((u8 *)ip + ip_hlen);
        if (tcp->dst_port != htons(port)) continue;
        if ((tcp->flags & (TCP_SYN | TCP_ACK)) != TCP_SYN) continue; /* a pure SYN opens a new connection */

        for (int i = 0; i < 6; i++) client_mac[i] = eth->src[i];
        client_ip = htonl(ip->src_ip);
        client_port = htons(tcp->src_port);
        their_seq = htonl(tcp->seq) + 1;
        got_syn = 1;
    }
    if (!got_syn) return 0;

    u16 local_port = port;
    u32 our_seq = 0x2000; /* toy ISN, same reasoning as tcp_get's */

    tcp_send_segment(client_ip, client_mac, local_port, client_port, our_seq, their_seq, TCP_SYN | TCP_ACK, 0, 0);
    our_seq++;

    struct tcp_header *tcp;
    u8 *payload;
    u32 paylen;
    int got_request = 0;
    u32 request_deadline = ticks() + WAN_TIMEOUT_TICKS;
    while (ticks() < request_deadline && !got_request) {
        u32 n = active_receive(rx, sizeof(rx));
        if (n == 0) continue;
        arp_maybe_reply(rx, n);
        if (!tcp_match(client_ip, local_port, client_port, rx, n, &tcp, &payload, &paylen)) continue;
        if (htonl(tcp->seq) != their_seq) continue;
        if (paylen > 0) { their_seq += paylen; got_request = 1; } /* don't care what it says, only one page to serve */
    }
    if (!got_request) return 0;

    tcp_send_segment(client_ip, client_mac, local_port, client_port, our_seq, their_seq, TCP_ACK, 0, 0);

    /* Stop-and-wait, one segment outstanding at a time: send a chunk, wait
       for its ACK before sending the next. No pipelining, no window
       scaling, but correct, and a real page is bigger than one segment
       (found immediately: a single-segment cap made anything beyond a toy
       string silently truncate). */
    const u8 *body = response;
    u32 sent = 0;
    while (sent < response_len) {
        u32 chunk = response_len - sent;
        if (chunk > TCP_MAX_PAYLOAD) chunk = TCP_MAX_PAYLOAD;

        tcp_send_segment(client_ip, client_mac, local_port, client_port, our_seq, their_seq, TCP_PSH | TCP_ACK, body + sent, chunk);
        u32 expect_ack = our_seq + chunk;

        int got_ack = 0;
        u32 ack_deadline = ticks() + WAN_TIMEOUT_TICKS;
        while (ticks() < ack_deadline && !got_ack) {
            u32 n = active_receive(rx, sizeof(rx));
            if (n == 0) continue;
            if (!tcp_match(client_ip, local_port, client_port, rx, n, &tcp, &payload, &paylen)) continue;
            if ((tcp->flags & TCP_ACK) && htonl(tcp->ack) == expect_ack) got_ack = 1;
        }
        if (!got_ack) return 0; /* real failure, the client never got this chunk, don't claim success */

        our_seq = expect_ack;
        sent += chunk;
    }

    tcp_send_segment(client_ip, client_mac, local_port, client_port, our_seq, their_seq, TCP_FIN | TCP_ACK, 0, 0);
    our_seq++;

    return 1;
}

#include "net.h"
#include "asmlib.h"
#include "e1000.h"
#include "firewall.h"
#include "shell.h"
#include "timer.h"

namespace {
constexpr uint16_t ETH_ARP  = 0x0806;
constexpr uint16_t ETH_IPV4 = 0x0800;
constexpr uint8_t  IP_ICMP  = 1;
constexpr uint8_t  IP_TCP   = 6;
constexpr uint8_t  IP_UDP   = 17;

struct [[gnu::packed]] EthHeader {
    uint8_t dst[6];
    uint8_t src[6];
    uint16_t type;
};

struct [[gnu::packed]] ArpPacket {
    uint16_t htype, ptype;
    uint8_t hlen, plen;
    uint16_t oper;
    uint8_t sha[6];
    uint32_t spa;
    uint8_t tha[6];
    uint32_t tpa;
};

struct [[gnu::packed]] IpHeader {
    uint8_t ver_ihl;
    uint8_t tos;
    uint16_t total_len;
    uint16_t id;
    uint16_t frag_off;
    uint8_t ttl;
    uint8_t proto;
    uint16_t checksum;
    uint32_t src;
    uint32_t dst;
};

struct [[gnu::packed]] IcmpHeader {
    uint8_t type, code;
    uint16_t checksum;
    uint16_t id, seq;
};

struct [[gnu::packed]] UdpHeader {
    uint16_t sport, dport, len, checksum;
};

struct [[gnu::packed]] TcpHeader {
    uint16_t sport, dport;
    uint32_t seq, ack;
    uint8_t off_res;
    uint8_t flags;
    uint16_t window;
    uint16_t checksum;
    uint16_t urgent;
};

struct ArpEntry {
    bool valid;
    uint32_t ip;
    uint8_t mac[6];
};

constexpr int ARP_CAP = 8;
ArpEntry arp_cache[ARP_CAP];
NetStats stats = {};
uint8_t rx_frame[1600];
uint8_t tx_frame[1600];
uint16_t ip_id_seq = 1;

// Waiters for synchronous poll calls.
volatile bool ping_got = false;
volatile uint16_t ping_expect_id = 0, ping_expect_seq = 0;

volatile bool udp_got = false;
uint16_t udp_wait_port = 0;
uint8_t udp_rx_buf[600];
int udp_rx_len = 0;

struct TcpConn {
    bool active;
    uint32_t remote_ip;
    uint16_t local_port, remote_port;
    uint32_t seq, ack;
    bool syn_acked, fin_seen, reset;  // reset: peer sent RST (port closed), fail fast
    char* rx_buf;
    int rx_cap, rx_len;
} tcp_conn = {};

inline uint16_t bswap16(uint16_t v) { return static_cast<uint16_t>((v >> 8) | (v << 8)); }
inline uint32_t bswap32(uint32_t v) {
    return ((v & 0xFFu) << 24) | ((v & 0xFF00u) << 8) |
           ((v & 0xFF0000u) >> 8) | ((v >> 24) & 0xFFu);
}

uint16_t ip_checksum(const void* data, int len) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint32_t sum = 0;
    for (int i = 0; i + 1 < len; i += 2) {
        sum += (static_cast<uint32_t>(p[i]) << 8) | p[i + 1];
    }
    if (len & 1) sum += static_cast<uint32_t>(p[len - 1]) << 8;
    while (sum >> 16) sum = (sum & 0xFFFFu) + (sum >> 16);
    return static_cast<uint16_t>(~sum & 0xFFFFu);
}

uint16_t transport_checksum(uint32_t src_ip, uint32_t dst_ip, uint8_t proto, const void* seg, int len) {
    uint32_t sum = 0;
    sum += (src_ip >> 16) & 0xFFFFu; sum += src_ip & 0xFFFFu;
    sum += (dst_ip >> 16) & 0xFFFFu; sum += dst_ip & 0xFFFFu;
    sum += proto;
    sum += static_cast<uint32_t>(len);
    const uint8_t* p = static_cast<const uint8_t*>(seg);
    for (int i = 0; i + 1 < len; i += 2) sum += (static_cast<uint32_t>(p[i]) << 8) | p[i + 1];
    if (len & 1) sum += static_cast<uint32_t>(p[len - 1]) << 8;
    while (sum >> 16) sum = (sum & 0xFFFFu) + (sum >> 16);
    return static_cast<uint16_t>(~sum & 0xFFFFu);
}

bool send_raw(const void* frame, uint16_t len) {
    if (!e1000_send(frame, len)) return false;
    stats.tx_packets++;
    stats.tx_bytes += len;
    return true;
}

void arp_insert(uint32_t ip, const uint8_t mac[6]) {
    for (ArpEntry& e : arp_cache) {
        if (e.valid && e.ip == ip) { memcpy(e.mac, mac, 6); return; }
    }
    for (ArpEntry& e : arp_cache) {
        if (!e.valid) { e.valid = true; e.ip = ip; memcpy(e.mac, mac, 6); return; }
    }
    arp_cache[0].ip = ip;
    memcpy(arp_cache[0].mac, mac, 6);
}

bool arp_lookup(uint32_t ip, uint8_t mac[6]) {
    for (const ArpEntry& e : arp_cache) {
        if (e.valid && e.ip == ip) { memcpy(mac, e.mac, 6); return true; }
    }
    return false;
}

void send_arp_request(uint32_t target_ip) {
    EthHeader* eth = reinterpret_cast<EthHeader*>(tx_frame);
    memset(eth->dst, 0xFF, 6);
    memcpy(eth->src, stats.mac, 6);
    eth->type = bswap16(ETH_ARP);

    ArpPacket* arp = reinterpret_cast<ArpPacket*>(tx_frame + sizeof(EthHeader));
    arp->htype = bswap16(1);
    arp->ptype = bswap16(0x0800);
    arp->hlen = 6;
    arp->plen = 4;
    arp->oper = bswap16(1);
    memcpy(arp->sha, stats.mac, 6);
    arp->spa = bswap32(stats.ip);
    memset(arp->tha, 0, 6);
    arp->tpa = bswap32(target_ip);
    send_raw(tx_frame, sizeof(EthHeader) + sizeof(ArpPacket));
}

bool resolve_next_hop(uint32_t dst_ip, uint8_t out_mac[6]) {
    if (dst_ip == 0xFFFFFFFFu) {
        memset(out_mac, 0xFF, 6);
        return true;
    }
    uint32_t hop = ((dst_ip & stats.netmask) == (stats.ip & stats.netmask)) ? dst_ip : stats.gateway;
    if (arp_lookup(hop, out_mac)) return true;
    for (int attempt = 0; attempt < 3; attempt++) {
        send_arp_request(hop);
        uint32_t end = timer_ticks() + 25;
        while (static_cast<int32_t>(timer_ticks() - end) < 0) {
            net_poll();
            if (arp_lookup(hop, out_mac)) return true;
        }
    }
    return false;
}

bool send_ipv4(uint32_t dst_ip, uint8_t proto, const void* payload, int plen, bool bcast = false) {
    if (plen + static_cast<int>(sizeof(EthHeader) + sizeof(IpHeader)) > 1514) return false;
    uint8_t dst_mac[6];
    if (!bcast) {
        uint16_t dport = (proto == IP_TCP || proto == IP_UDP) && plen >= 4
            ? static_cast<uint16_t>((static_cast<const uint8_t*>(payload)[2] << 8) | static_cast<const uint8_t*>(payload)[3]) : 0;
        if (!fw_check(false, proto, dst_ip, dport)) return false;
    }
    if (bcast) memset(dst_mac, 0xFF, 6);
    else if (!resolve_next_hop(dst_ip, dst_mac)) return false;

    EthHeader* eth = reinterpret_cast<EthHeader*>(tx_frame);
    memcpy(eth->dst, dst_mac, 6);
    memcpy(eth->src, stats.mac, 6);
    eth->type = bswap16(ETH_IPV4);

    IpHeader* ip = reinterpret_cast<IpHeader*>(tx_frame + sizeof(EthHeader));
    ip->ver_ihl = 0x45;
    ip->tos = 0;
    ip->total_len = bswap16(static_cast<uint16_t>(sizeof(IpHeader) + plen));
    ip->id = bswap16(ip_id_seq++);
    ip->frag_off = 0;
    ip->ttl = 64;
    ip->proto = proto;
    ip->checksum = 0;
    ip->src = bswap32(bcast ? 0 : stats.ip);
    ip->dst = bswap32(dst_ip);
    ip->checksum = bswap16(ip_checksum(ip, sizeof(IpHeader)));

    memcpy(tx_frame + sizeof(EthHeader) + sizeof(IpHeader), payload, static_cast<size_t>(plen));
    return send_raw(tx_frame, static_cast<uint16_t>(sizeof(EthHeader) + sizeof(IpHeader) + plen));
}

bool send_udp(uint32_t dst_ip, uint16_t sport, uint16_t dport, const void* data, int len, bool bcast = false) {
    uint8_t seg[1472];
    if (len + static_cast<int>(sizeof(UdpHeader)) > static_cast<int>(sizeof(seg))) return false;
    UdpHeader* udp = reinterpret_cast<UdpHeader*>(seg);
    udp->sport = bswap16(sport);
    udp->dport = bswap16(dport);
    udp->len = bswap16(static_cast<uint16_t>(sizeof(UdpHeader) + len));
    udp->checksum = 0;
    if (len > 0) memcpy(seg + sizeof(UdpHeader), data, static_cast<size_t>(len));
    return send_ipv4(dst_ip, IP_UDP, seg, static_cast<int>(sizeof(UdpHeader)) + len, bcast);
}

bool send_tcp(uint8_t flags, const void* data = nullptr, int len = 0) {
    uint8_t seg[1460];
    if (len + static_cast<int>(sizeof(TcpHeader)) > static_cast<int>(sizeof(seg))) return false;
    TcpHeader* tcp = reinterpret_cast<TcpHeader*>(seg);
    memset(tcp, 0, sizeof(TcpHeader));
    tcp->sport = bswap16(tcp_conn.local_port);
    tcp->dport = bswap16(tcp_conn.remote_port);
    tcp->seq = bswap32(tcp_conn.seq);
    tcp->ack = bswap32(tcp_conn.ack);
    tcp->off_res = 0x50;  // 20-byte header
    tcp->flags = flags;
    tcp->window = bswap16(8192);
    if (len > 0) memcpy(seg + sizeof(TcpHeader), data, static_cast<size_t>(len));
    int total = static_cast<int>(sizeof(TcpHeader)) + len;
    tcp->checksum = bswap16(transport_checksum(stats.ip, tcp_conn.remote_ip, IP_TCP, seg, total));
    return send_ipv4(tcp_conn.remote_ip, IP_TCP, seg, total);
}

void handle_arp(const ArpPacket* arp) {
    if (bswap16(arp->htype) != 1 || bswap16(arp->ptype) != 0x0800) return;
    uint32_t spa = bswap32(arp->spa);
    arp_insert(spa, arp->sha);
    if (bswap16(arp->oper) == 1 && bswap32(arp->tpa) == stats.ip && stats.ip != 0) {
        EthHeader* eth = reinterpret_cast<EthHeader*>(tx_frame);
        memcpy(eth->dst, arp->sha, 6);
        memcpy(eth->src, stats.mac, 6);
        eth->type = bswap16(ETH_ARP);
        ArpPacket* rep = reinterpret_cast<ArpPacket*>(tx_frame + sizeof(EthHeader));
        *rep = *arp;
        rep->oper = bswap16(2);
        memcpy(rep->sha, stats.mac, 6);
        rep->spa = bswap32(stats.ip);
        memcpy(rep->tha, arp->sha, 6);
        rep->tpa = arp->spa;
        send_raw(tx_frame, sizeof(EthHeader) + sizeof(ArpPacket));
    }
}

void handle_ipv4(const uint8_t* pkt, int len) {
    if (len < static_cast<int>(sizeof(IpHeader))) return;
    const IpHeader* ip = reinterpret_cast<const IpHeader*>(pkt);
    int ihl = (ip->ver_ihl & 0x0F) * 4;
    int total = bswap16(ip->total_len);
    if (ihl < 20 || total < ihl || total > len) return;
    const uint8_t* pay = pkt + ihl;
    int plen = total - ihl;
    uint32_t src_ip = bswap32(ip->src);
    uint16_t sport = (ip->proto == IP_TCP || ip->proto == IP_UDP) && plen >= 4
        ? static_cast<uint16_t>((pay[0] << 8) | pay[1]) : 0;
    if (!fw_check(true, ip->proto, src_ip, sport)) return;

    if (ip->proto == IP_ICMP && plen >= static_cast<int>(sizeof(IcmpHeader))) {
        const IcmpHeader* ic = reinterpret_cast<const IcmpHeader*>(pay);
        if (ic->type == 0 && bswap16(ic->id) == ping_expect_id && bswap16(ic->seq) == ping_expect_seq) {
            ping_got = true;
        }
    } else if (ip->proto == IP_UDP && plen >= static_cast<int>(sizeof(UdpHeader))) {
        const UdpHeader* udp = reinterpret_cast<const UdpHeader*>(pay);
        uint16_t dport = bswap16(udp->dport);
        int ulen = bswap16(udp->len) - static_cast<int>(sizeof(UdpHeader));
        if (dport == udp_wait_port && ulen > 0 && ulen <= plen - static_cast<int>(sizeof(UdpHeader))) {
            int cpy = ulen < static_cast<int>(sizeof(udp_rx_buf)) ? ulen : static_cast<int>(sizeof(udp_rx_buf));
            memcpy(udp_rx_buf, pay + sizeof(UdpHeader), static_cast<size_t>(cpy));
            udp_rx_len = cpy;
            udp_got = true;
        }
    } else if (ip->proto == IP_TCP && tcp_conn.active && src_ip == tcp_conn.remote_ip &&
               plen >= static_cast<int>(sizeof(TcpHeader))) {
        const TcpHeader* tcp = reinterpret_cast<const TcpHeader*>(pay);
        if (bswap16(tcp->dport) != tcp_conn.local_port || bswap16(tcp->sport) != tcp_conn.remote_port) return;
        int thl = ((tcp->off_res >> 4) & 0x0F) * 4;
        if (thl < 20 || thl > plen) return;
        const uint8_t* data = pay + thl;
        int dlen = plen - thl;

        if (tcp->flags & 0x04) { tcp_conn.reset = true; return; }  // RST
        if ((tcp->flags & 0x12) == 0x12 && !tcp_conn.syn_acked) {  // SYN+ACK
            tcp_conn.ack = bswap32(tcp->seq) + 1;
            tcp_conn.syn_acked = true;
            send_tcp(0x10);  // ACK
            return;
        }
        if (dlen > 0 && bswap32(tcp->seq) == tcp_conn.ack) {
            int avail = tcp_conn.rx_cap - 1 - tcp_conn.rx_len;
            int cpy = dlen < avail ? dlen : avail;
            if (cpy > 0) {
                memcpy(tcp_conn.rx_buf + tcp_conn.rx_len, data, static_cast<size_t>(cpy));
                tcp_conn.rx_len += cpy;
                tcp_conn.rx_buf[tcp_conn.rx_len] = '\0';
            }
            tcp_conn.ack += static_cast<uint32_t>(dlen);
            send_tcp(0x10);  // ACK
        }
        if (tcp->flags & 0x01) {  // FIN
            tcp_conn.ack += 1;
            tcp_conn.fin_seen = true;
            send_tcp(0x10);
        }
    }
}

uint32_t make_ip(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    return (static_cast<uint32_t>(a) << 24) | (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(c) << 8) | d;
}
}  // namespace

void net_init() {
    stats = {};
    fw_load();
    if (!e1000_init()) return;
    stats.nic_ready = true;
    stats.link_up = e1000_link_up();
    e1000_mac(stats.mac);
    // QEMU SLIRP fallback defaults (overridden by net_dhcp() when DHCP server replies).
    stats.ip = make_ip(10, 0, 2, 15);
    stats.netmask = make_ip(255, 255, 255, 0);
    stats.gateway = make_ip(10, 0, 2, 2);
    stats.dns = make_ip(10, 0, 2, 3);
    net_dhcp();
}

void net_poll() {
    if (!stats.nic_ready) return;
    for (int limit = 0; limit < 16; limit++) {
        int len = e1000_recv(rx_frame, sizeof(rx_frame));
        if (len <= 0) break;
        stats.rx_packets++;
        stats.rx_bytes += static_cast<uint32_t>(len);
        if (len < static_cast<int>(sizeof(EthHeader))) continue;
        const EthHeader* eth = reinterpret_cast<const EthHeader*>(rx_frame);
        uint16_t type = bswap16(eth->type);
        if (type == ETH_ARP && len >= static_cast<int>(sizeof(EthHeader) + sizeof(ArpPacket))) {
            handle_arp(reinterpret_cast<const ArpPacket*>(rx_frame + sizeof(EthHeader)));
        } else if (type == ETH_IPV4) {
            handle_ipv4(rx_frame + sizeof(EthHeader), len - static_cast<int>(sizeof(EthHeader)));
        }
    }
}

bool net_dhcp() {
    if (!stats.nic_ready) return false;
    uint8_t pkt[300];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 1; pkt[1] = 1; pkt[2] = 6;  // BOOTREQUEST, Ethernet
    pkt[4] = 0x54; pkt[5] = 0x52; pkt[6] = 0x49; pkt[7] = 0x4F;  // xid "TRIO"
    pkt[10] = 0x80;  // broadcast flag
    memcpy(pkt + 28, stats.mac, 6);
    pkt[236] = 99; pkt[237] = 130; pkt[238] = 83; pkt[239] = 99;  // magic cookie
    pkt[240] = 53; pkt[241] = 1; pkt[242] = 1;  // DHCPDISCOVER
    pkt[243] = 255;

    udp_wait_port = 68;
    udp_got = false;
    send_udp(0xFFFFFFFFu, 68, 67, pkt, 244, true);

    uint32_t end = timer_ticks() + 100;
    while (static_cast<int32_t>(timer_ticks() - end) < 0) {
        net_poll();
        if (udp_got && udp_rx_len >= 240 && udp_rx_buf[0] == 2) {
            uint32_t yiaddr = (static_cast<uint32_t>(udp_rx_buf[16]) << 24) |
                              (static_cast<uint32_t>(udp_rx_buf[17]) << 16) |
                              (static_cast<uint32_t>(udp_rx_buf[18]) << 8) | udp_rx_buf[19];
            if (yiaddr != 0) {
                stats.ip = yiaddr;
                // Parse DHCP options for subnet mask (1), router (3), DNS (6).
                int i = 240;
                while (i < udp_rx_len && udp_rx_buf[i] != 255) {
                    uint8_t opt = udp_rx_buf[i++];
                    if (opt == 0) continue;
                    if (i >= udp_rx_len) break;
                    uint8_t olen = udp_rx_buf[i++];
                    if (i + olen > udp_rx_len) break;
                    if (olen >= 4) {
                        uint32_t val = (static_cast<uint32_t>(udp_rx_buf[i]) << 24) |
                                       (static_cast<uint32_t>(udp_rx_buf[i + 1]) << 16) |
                                       (static_cast<uint32_t>(udp_rx_buf[i + 2]) << 8) | udp_rx_buf[i + 3];
                        if (opt == 1) stats.netmask = val;
                        else if (opt == 3) stats.gateway = val;
                        else if (opt == 6) stats.dns = val;
                    }
                    i += olen;
                }
                // Send DHCPREQUEST to acknowledge lease.
                pkt[242] = 3;
                pkt[243] = 50; pkt[244] = 4;
                pkt[245] = udp_rx_buf[16]; pkt[246] = udp_rx_buf[17];
                pkt[247] = udp_rx_buf[18]; pkt[248] = udp_rx_buf[19];
                pkt[249] = 255;
                send_udp(0xFFFFFFFFu, 68, 67, pkt, 250, true);
                stats.dhcp_ok = true;
                return true;
            }
        }
    }
    return false;
}

bool net_ping(uint32_t ip, uint32_t* out_rtt_ms) {
    if (!stats.nic_ready) return false;
    IcmpHeader ic = {};
    ic.type = 8;
    ic.id = bswap16(0x5452);
    ic.seq = bswap16(ip_id_seq);
    ic.checksum = bswap16(ip_checksum(&ic, sizeof(ic)));

    ping_expect_id = 0x5452;
    ping_expect_seq = ip_id_seq;
    ping_got = false;

    uint32_t start = timer_ticks();
    if (!send_ipv4(ip, IP_ICMP, &ic, sizeof(ic))) return false;
    uint32_t end = start + 150;
    while (static_cast<int32_t>(timer_ticks() - end) < 0) {
        net_poll();
        if (ping_got) {
            if (out_rtt_ms) *out_rtt_ms = (timer_ticks() - start) * 10;
            return true;
        }
    }
    return false;
}

bool net_dns_resolve(const char* host, uint32_t* out_ip) {
    if (!host || !*host || !out_ip) return false;
    if (net_parse_ipv4(host, out_ip)) return true;
    if (!stats.nic_ready || !stats.dns) return false;

    uint8_t q[128];
    memset(q, 0, sizeof(q));
    q[0] = 0x54; q[1] = 0x52;  // txid
    q[2] = 0x01;               // recursion desired
    q[5] = 1;                  // 1 question
    int pos = 12;
    const char* p = host;
    while (*p && pos < 110) {
        int lpos = pos++;
        int len = 0;
        while (*p && *p != '.' && pos < 115) {
            q[pos++] = static_cast<uint8_t>(*p++);
            len++;
        }
        q[lpos] = static_cast<uint8_t>(len);
        if (*p == '.') p++;
    }
    q[pos++] = 0;
    q[pos++] = 0; q[pos++] = 1;  // QTYPE A
    q[pos++] = 0; q[pos++] = 1;  // QCLASS IN

    udp_wait_port = 53053;
    udp_got = false;
    if (!send_udp(stats.dns, 53053, 53, q, pos)) return false;

    uint32_t end = timer_ticks() + 150;
    while (static_cast<int32_t>(timer_ticks() - end) < 0) {
        net_poll();
        if (udp_got && udp_rx_len >= 12 && udp_rx_buf[0] == 0x54 && udp_rx_buf[1] == 0x52) {
            uint16_t ancount = (static_cast<uint16_t>(udp_rx_buf[6]) << 8) | udp_rx_buf[7];
            if (ancount == 0) return false;
            int idx = 12;
            while (idx < udp_rx_len && udp_rx_buf[idx] != 0) {
                if ((udp_rx_buf[idx] & 0xC0) == 0xC0) { idx += 2; break; }
                idx += udp_rx_buf[idx] + 1;
            }
            if (idx < udp_rx_len && udp_rx_buf[idx] == 0) idx++;
            idx += 4;  // skip QTYPE + QCLASS
            for (uint16_t a = 0; a < ancount && idx + 12 <= udp_rx_len; a++) {
                if ((udp_rx_buf[idx] & 0xC0) == 0xC0) idx += 2;
                else {
                    while (idx < udp_rx_len && udp_rx_buf[idx] != 0) idx += udp_rx_buf[idx] + 1;
                    idx++;
                }
                if (idx + 10 > udp_rx_len) break;
                uint16_t rtype = (static_cast<uint16_t>(udp_rx_buf[idx]) << 8) | udp_rx_buf[idx + 1];
                uint16_t rdlen = (static_cast<uint16_t>(udp_rx_buf[idx + 8]) << 8) | udp_rx_buf[idx + 9];
                idx += 10;
                if (rtype == 1 && rdlen == 4 && idx + 4 <= udp_rx_len) {
                    *out_ip = make_ip(udp_rx_buf[idx], udp_rx_buf[idx + 1],
                                      udp_rx_buf[idx + 2], udp_rx_buf[idx + 3]);
                    return true;
                }
                idx += rdlen;
            }
            return false;
        }
    }
    return false;
}

HttpStatus net_http_get(const char* url, char* out, int cap, int* out_len) {
    if (!url || !*url || !out || cap <= 1) return HttpStatus::BadUrl;
    if (memcmp(url, "https://", 8) == 0) return HttpStatus::TlsUnsupported;
    if (!stats.nic_ready) return HttpStatus::NoNic;

    const char* p = url;
    if (memcmp(p, "http://", 7) == 0) p += 7;
    char host[64];
    int hlen = 0;
    while (*p && *p != '/' && *p != ':' && hlen < 63) host[hlen++] = *p++;
    host[hlen] = '\0';
    if (!hlen) return HttpStatus::BadUrl;

    uint16_t port = 80;
    if (*p == ':') {
        p++;
        uint32_t pv = 0;
        while (*p >= '0' && *p <= '9') { pv = pv * 10 + (*p++ - '0'); }
        if (pv > 0 && pv <= 65535) port = static_cast<uint16_t>(pv);
    }
    const char* path = (*p == '/') ? p : "/";

    uint32_t ip = 0;
    if (!net_dns_resolve(host, &ip)) return HttpStatus::DnsFailed;

    tcp_conn = {};
    tcp_conn.active = true;
    tcp_conn.remote_ip = ip;
    // Rolling ephemeral port: two requests in the same tick must not reuse a 4-tuple the host
    // (SLIRP) still holds in FIN/TIME_WAIT, or the second SYN is silently dropped.
    static uint16_t next_port = 0;
    next_port = static_cast<uint16_t>((next_port + 1 + (timer_ticks() & 7)) & 0x3FFF);
    tcp_conn.local_port = static_cast<uint16_t>(49152 + next_port);
    tcp_conn.remote_port = port;
    tcp_conn.seq = 0x1000 + timer_ticks();
    tcp_conn.rx_buf = out;
    tcp_conn.rx_cap = cap;
    out[0] = '\0';

    fw_note_connect(ip, port);
    if (!send_tcp(0x02)) { tcp_conn.active = false; return HttpStatus::ConnectFailed; }  // SYN
    tcp_conn.seq++;

    uint32_t end = timer_ticks() + 200;
    while (static_cast<int32_t>(timer_ticks() - end) < 0 && !tcp_conn.syn_acked && !tcp_conn.reset) net_poll();
    if (!tcp_conn.syn_acked) { tcp_conn.active = false; return HttpStatus::ConnectFailed; }

    char req[640];  // room for Alex acks/context (~500-char paths)
    int rlen = 0;
    const char* s1 = "GET ";
    for (int i = 0; s1[i]; i++) req[rlen++] = s1[i];
    for (int i = 0; path[i] && rlen < 500; i++) req[rlen++] = path[i];
    const char* s2 = " HTTP/1.1\r\nHost: ";
    for (int i = 0; s2[i]; i++) req[rlen++] = s2[i];
    for (int i = 0; host[i] && rlen < 560; i++) req[rlen++] = host[i];
    const char* s3 = "\r\nUser-Agent: TriOS/3.0\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
    for (int i = 0; s3[i] && rlen < 638; i++) req[rlen++] = s3[i];

    send_tcp(0x18, req, rlen);  // PSH+ACK
    tcp_conn.seq += static_cast<uint32_t>(rlen);

    end = timer_ticks() + 250;
    int last_rx = 0;
    uint32_t idle_since = timer_ticks();
    while (static_cast<int32_t>(timer_ticks() - end) < 0 && !tcp_conn.fin_seen && !tcp_conn.reset &&
           tcp_conn.rx_len < cap - 1) {
        net_poll();
        if (tcp_conn.rx_len != last_rx) {
            last_rx = tcp_conn.rx_len;
            idle_since = timer_ticks();
        } else if (last_rx > 0 && (timer_ticks() - idle_since) >= 35) {
            // Stop waiting on HTTP/1.1 keep-alive servers that leave the socket open after sending body.
            break;
        }
    }
    send_tcp(0x11);  // FIN+ACK
    tcp_conn.active = false;
    if (out_len) *out_len = tcp_conn.rx_len;
    return tcp_conn.rx_len > 0 ? HttpStatus::Ok : HttpStatus::ConnectFailed;
}

bool net_parse_ipv4(const char* text, uint32_t* out_ip) {
    if (!text || !out_ip) return false;
    uint32_t octets[4] = {};
    int idx = 0;
    uint32_t val = 0;
    bool has_digit = false;
    for (const char* p = text; ; p++) {
        if (*p >= '0' && *p <= '9') {
            val = val * 10 + static_cast<uint32_t>(*p - '0');
            if (val > 255) return false;
            has_digit = true;
        } else if (*p == '.' || *p == '\0') {
            if (!has_digit || idx >= 4) return false;
            octets[idx++] = val;
            val = 0;
            has_digit = false;
            if (*p == '\0') break;
        } else {
            return false;
        }
    }
    if (idx != 4) return false;
    *out_ip = make_ip(static_cast<uint8_t>(octets[0]), static_cast<uint8_t>(octets[1]),
                      static_cast<uint8_t>(octets[2]), static_cast<uint8_t>(octets[3]));
    return true;
}

void net_format_ipv4(uint32_t ip, char* out, int cap) {
    if (!out || cap < 16) return;
    int pos = 0;
    for (int i = 0; i < 4; i++) {
        uint8_t b = static_cast<uint8_t>((ip >> (24 - i * 8)) & 0xFF);
        char tmp[4]; int n = 0;
        do { tmp[n++] = static_cast<char>('0' + b % 10); b /= 10; } while (b);
        while (n > 0) out[pos++] = tmp[--n];
        if (i < 3) out[pos++] = '.';
    }
    out[pos] = '\0';
}

NetStats net_stats() {
    stats.link_up = e1000_link_up();
    return stats;
}

const char* net_http_message(HttpStatus st) {
    switch (st) {
        case HttpStatus::Ok: return "OK";
        case HttpStatus::NoNic: return "No network adapter detected (start QEMU with e1000 NIC)";
        case HttpStatus::TlsUnsupported: return "HTTPS/TLS not yet integrated (plain http:// only)";
        case HttpStatus::BadUrl: return "Invalid URL";
        case HttpStatus::DnsFailed: return "DNS lookup failed";
        case HttpStatus::ConnectFailed: return "TCP connection failed or timed out";
    }
    return "Unknown network error";
}

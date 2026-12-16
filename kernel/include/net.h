// Network stack: Ethernet, ARP, IPv4, ICMP, DHCP, UDP, DNS, and HTTP/1.1 over TCP.
#pragma once
#include <stdint.h>

struct NetStats {
    bool nic_ready;
    bool link_up;
    bool dhcp_ok;
    uint8_t mac[6];
    uint32_t ip;
    uint32_t netmask;
    uint32_t gateway;
    uint32_t dns;
    uint32_t tx_packets;
    uint32_t rx_packets;
    uint32_t tx_bytes;
    uint32_t rx_bytes;
};

enum class HttpStatus { Ok, NoNic, TlsUnsupported, BadUrl, DnsFailed, ConnectFailed };

void net_init();
void net_poll();
bool net_dhcp();
bool net_ping(uint32_t ip, uint32_t* out_rtt_ms = nullptr);
bool net_dns_resolve(const char* host, uint32_t* out_ip);
HttpStatus net_http_get(const char* url, char* out, int cap, int* out_len);
bool net_parse_ipv4(const char* text, uint32_t* out_ip);
void net_format_ipv4(uint32_t ip, char* out, int cap);
NetStats net_stats();
const char* net_http_message(HttpStatus st);

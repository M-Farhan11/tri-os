// Packet filter for the IPv4 stack. Rules match direction, protocol, remote IP and remote port
// (destination port when sending, source port when receiving); first match wins, default allow.
// Rule changes need an admin session and persist in system/firewall.rules (FS_MODE_PRIVATE).
#pragma once
#include <stdint.h>

constexpr int FW_MAX_RULES = 8;
constexpr uint8_t FW_ANY = 0, FW_ICMP = 1, FW_TCP = 6, FW_UDP = 17;

struct FwRule {
    bool used;
    bool deny;
    bool inbound;
    uint8_t proto;   // FW_ANY / FW_ICMP / FW_TCP / FW_UDP
    uint16_t port;   // 0 = any
    uint32_t ip;     // 0 = any
    uint32_t hits;
};

struct NetEvent {
    uint32_t tick;
    bool inbound, blocked;
    uint8_t proto;
    uint32_t ip;
    uint16_t port;
};

bool fw_check(bool inbound, uint8_t proto, uint32_t remote_ip, uint16_t remote_port);  // called per packet
void fw_note_connect(uint32_t ip, uint16_t port);  // outbound TCP connection attempt (monitoring)
bool fw_add(const FwRule& rule);  // admin only; false if denied or full
bool fw_remove(int index);        // admin only
const FwRule* fw_rule(int index); // nullptr for empty slots
bool fw_enabled();
bool fw_set_enabled(bool on);     // admin only
void fw_load();                   // from disk, at boot
int fw_events(NetEvent* out, int cap);  // newest first
const char* fw_proto_name(uint8_t proto);

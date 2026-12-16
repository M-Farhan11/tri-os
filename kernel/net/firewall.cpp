#include "firewall.h"
#include "asmlib.h"
#include "auth.h"
#include "cpu.h"
#include "kstat.h"
#include "ramfs.h"
#include "timer.h"

namespace {
constexpr char RULES_FILE[] = "system/firewall.rules";
constexpr int EVENTS = 16;

struct Stored {
    bool enabled;
    FwRule rules[FW_MAX_RULES];
};

Stored cfg = {true, {}};
NetEvent events[EVENTS];
int ev_count = 0;

void record(bool inbound, bool blocked, uint8_t proto, uint32_t ip, uint16_t port) {
    NetEvent& e = events[ev_count % EVENTS];
    e = {timer_ticks(), inbound, blocked, proto, ip, port};
    ev_count++;
}

bool save() {
    fs_mkdir("system");
    return fs_write_as(RULES_FILE, reinterpret_cast<const char*>(&cfg), sizeof(cfg), 0, FS_MODE_PRIVATE) == FsStatus::Ok;
}
}  // namespace

bool fw_check(bool inbound, uint8_t proto, uint32_t remote_ip, uint16_t remote_port) {
    if (!cfg.enabled) return true;
    for (FwRule& r : cfg.rules) {
        if (!r.used || r.inbound != inbound) continue;
        if (r.proto != FW_ANY && r.proto != proto) continue;
        if (r.ip && r.ip != remote_ip) continue;
        if (r.port && r.port != remote_port) continue;
        r.hits++;
        if (r.deny) {
            kstats.fw_blocked++;
            record(inbound, true, proto, remote_ip, remote_port);
        }
        return !r.deny;
    }
    return true;
}

void fw_note_connect(uint32_t ip, uint16_t port) { record(false, false, FW_TCP, ip, port); }

bool fw_add(const FwRule& rule) {
    if (!auth_is_admin()) return false;
    for (FwRule& r : cfg.rules) {
        if (r.used) continue;
        {
            InterruptLock lock;
            r = rule;
            r.used = true;
            r.hits = 0;
        }
        audit_log("FIREWALL_RULE_ADDED", rule.deny ? "deny" : "allow");
        return save();
    }
    return false;
}

bool fw_remove(int index) {
    if (!auth_is_admin() || index < 0 || index >= FW_MAX_RULES || !cfg.rules[index].used) return false;
    {
        InterruptLock lock;
        cfg.rules[index].used = false;
    }
    audit_log("FIREWALL_RULE_REMOVED", "");
    return save();
}

const FwRule* fw_rule(int index) {
    return index >= 0 && index < FW_MAX_RULES && cfg.rules[index].used ? &cfg.rules[index] : nullptr;
}

bool fw_enabled() { return cfg.enabled; }

bool fw_set_enabled(bool on) {
    if (!auth_is_admin()) return false;
    cfg.enabled = on;
    audit_log(on ? "FIREWALL_ON" : "FIREWALL_OFF", "");
    return save();
}

void fw_load() {
    const File* f = fs_find(RULES_FILE);
    if (f && f->data && f->size == sizeof(cfg)) memcpy(&cfg, f->data, sizeof(cfg));
    for (FwRule& r : cfg.rules) r.hits = 0;
}

int fw_events(NetEvent* out, int cap) {
    int n = 0;
    for (int i = ev_count - 1; i >= 0 && i >= ev_count - EVENTS && n < cap; i--) out[n++] = events[i % EVENTS];
    return n;
}

const char* fw_proto_name(uint8_t proto) {
    return proto == FW_ICMP ? "icmp" : proto == FW_TCP ? "tcp" : proto == FW_UDP ? "udp" : "any";
}

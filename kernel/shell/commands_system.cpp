// General commands.
#include "asmlib.h"
#include "auth.h"
#include "console.h"
#include "cpu.h"
#include "desktop.h"
#include "klog.h"
#include "net.h"
#include "ports.h"
#include "ramfs.h"
#include "sha256.h"
#include "shell.h"
#include "timer.h"
#include "version.h"
#include "vga.h"

namespace {
void cmd_clear(const Args&) { vga_clear(); }

void cmd_echo(const Args& args) { kprintf("%s\n", args.rest(1)); }

void cmd_about(const Args&) {
    kprintf("TriOS %s\n", TRIOS_VERSION);
    kprintf("A 32-bit x86 kernel: Assembly at the bottom, C++ on top.\n");
    kprintf("Semester project, Computer Organization and Assembly Language.\n");
}

const char* const color_names[16] = {
    "black", "blue", "green", "cyan", "red", "magenta", "brown", "lightgray",
    "darkgray", "lightblue", "lightgreen", "lightcyan", "lightred", "pink", "yellow", "white",
};

int find_color(const char* name) {
    for (int i = 0; i < 16; i++) {
        if (strcmp(color_names[i], name) == 0) return i;
    }
    return -1;
}

void cmd_color(const Args& args) {
    if (args.count == 1) {
        for (int i = 0; i < 16; i++) kprintf("%-11s%s", color_names[i], i % 4 == 3 ? "\n" : "");
        return;
    }
    int foreground = find_color(args.values[1]);
    int background = args.count > 2 ? find_color(args.values[2]) : static_cast<int>(vga_background());
    if (foreground < 0 || background < 0) {
        kprintf("Unknown color. Type 'color' to list them.\n");
    } else if (foreground == background) {
        kprintf("Text and background must differ.\n");
    } else {
        vga_set_color(static_cast<Color>(foreground), static_cast<Color>(background));
    }
}

void cmd_history(const Args&) { shell_history(); }

void cmd_uptime(const Args&) {
    uint32_t seconds = timer_seconds();
    kprintf("Up %02u:%02u:%02u (%u timer ticks)\n",
            seconds / 3600, seconds / 60 % 60, seconds % 60, timer_ticks());
}

void cmd_reboot(const Args&) {
    kprintf("Rebooting...\n");
    cpu_disable_interrupts();
    while (inb(0x64) & 2) {}  // wait until the keyboard controller is ready
    outb(0x64, 0xFE);         // it is wired to the CPU reset line
    cpu_halt();
}

void cmd_halt(const Args&) {
    kprintf("Powering off...\n");
    outw(0x604, 0x2000);  // QEMU's ACPI power-off port
    kprintf("System halted. You can close the window.\n");
    cpu_halt();
}

void cmd_crash(const Args&) { cpu_divide_by_zero(); }

void cmd_dmesg(const Args&) {
    int count = klog_count();
    for (int i = 0; i < count; i++) {
        const KlogEntry* e = klog_entry(i);
        if (!e) continue;
        kprintf("[%4u.%02u] %s\n", e->tick / 100, e->tick % 100, e->text);
    }
}

void cmd_net(const Args&) {
    NetStats s = net_stats();
    if (!s.nic_ready) {
        kprintf("NIC: not detected\n");
        return;
    }
    char ip[16], gw[16], dns[16];
    net_format_ipv4(s.ip, ip, sizeof(ip));
    net_format_ipv4(s.gateway, gw, sizeof(gw));
    net_format_ipv4(s.dns, dns, sizeof(dns));
    kprintf("NIC e1000 MAC=%02x:%02x:%02x:%02x:%02x:%02x link=%s dhcp=%s\n",
            s.mac[0], s.mac[1], s.mac[2], s.mac[3], s.mac[4], s.mac[5],
            s.link_up ? "up" : "down", s.dhcp_ok ? "ok" : "static");
    kprintf("IP=%s GW=%s DNS=%s TX=%u RX=%u\n", ip, gw, dns, s.tx_packets, s.rx_packets);
}

void cmd_ping(const Args& args) {
    uint32_t ip = 0;
    if (!net_dns_resolve(args.values[1], &ip)) {
        kprintf("ping: cannot resolve %s\n", args.values[1]);
        return;
    }
    char ips[16];
    net_format_ipv4(ip, ips, sizeof(ips));
    uint32_t rtt = 0;
    if (net_ping(ip, &rtt)) kprintf("Reply from %s: time=%u ms\n", ips, rtt);
    else kprintf("Request timed out for %s\n", ips);
}

void cmd_desktop(const Args&) { desktop_run(); }

void cmd_sectest(const Args&) {
    // 1. NIST FIPS 180-4 SHA-256("abc") test vector
    uint8_t digest[32];
    sha256(reinterpret_cast<const uint8_t*>("abc"), 3, digest);
    static const uint8_t EXPECT[32] = {
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea,
        0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
        0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c,
        0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad,
    };
    if (!ct_equal(digest, EXPECT, 32)) {
        kprintf("sectest FAIL: sha256 vector mismatch\n");
        return;
    }

    // 1b. Entropy CSPRNG produces non-repeating non-zero bytes
    uint8_t r1[16], r2[16];
    csprng_bytes(r1, sizeof(r1));
    csprng_bytes(r2, sizeof(r2));
    if (ct_equal(r1, r2, sizeof(r1))) {
        kprintf("sectest FAIL: csprng repeated\n");
        return;
    }

    // 2. Admin login, lock/unlock, and owner ACL read access
    uint32_t wait_s = 0;
    if (auth_login("admin", "trios", &wait_s) != LoginResult::Ok || !auth_is_admin()) {
        kprintf("sectest FAIL: admin login\n");
        return;
    }
    auth_lock();
    if (!auth_is_locked() || auth_unlock("wrong", &wait_s) || !auth_unlock("trios", &wait_s)) {
        kprintf("sectest FAIL: lock/unlock\n");
        return;
    }
    const File* audit = fs_find("system/audit.log");
    const File* users = fs_find("system/users.db");
    if (!audit || !users || !fs_can_read(audit)) {
        kprintf("sectest FAIL: admin ACL check\n");
        return;
    }

    // 3. Standard user ACL isolation: guest cannot read audit.log or modify users.db
    if (auth_login("guest", "guest", &wait_s) != LoginResult::Ok || auth_is_admin()) {
        kprintf("sectest FAIL: guest login\n");
        return;
    }
    if (fs_can_read(audit) || fs_can_write(users)) {
        auth_logout();
        kprintf("sectest FAIL: ACL allowed guest access\n");
        return;
    }

    // 4. Brute-force throttling
    if (auth_login("guest", "wrong", &wait_s) != LoginResult::BadCredentials ||
        auth_login("guest", "wrong", &wait_s) != LoginResult::BadCredentials ||
        auth_login("guest", "wrong", &wait_s) != LoginResult::Throttled) {
        auth_logout();
        kprintf("sectest FAIL: login throttling\n");
        return;
    }
    auth_logout();
    kprintf("sectest PASS: sha256 auth lock acl\n");
}

const Command commands[] = {
    {"help", "help [command]", "List commands or explain one", 0, shell_help},
    {"clear", "clear", "Clear the screen", 0, cmd_clear},
    {"echo", "echo <text>", "Print text", 0, cmd_echo},
    {"about", "about", "Show version and project information", 0, cmd_about},
    {"color", "color [text] [background]", "List or set screen colors", 0, cmd_color},
    {"history", "history", "Show recent commands (also: up and down keys)", 0, cmd_history},
    {"uptime", "uptime", "Show the time since boot", 0, cmd_uptime},
    {"dmesg", "dmesg", "Show kernel initialization and diagnostic logs", 0, cmd_dmesg},
    {"net", "net", "Show network adapter status and IP configuration", 0, cmd_net},
    {"ping", "ping <ip|host>", "Send an ICMP echo request", 1, cmd_ping},
    {"desktop", "desktop", "Start the graphical desktop environment", 0, cmd_desktop},
    {"sectest", "sectest", "Verify SHA-256, authentication throttling and file ACLs", 0, cmd_sectest},
    {"reboot", "reboot", "Restart the machine", 0, cmd_reboot},
    {"halt", "halt", "Power off", 0, cmd_halt},
    {"crash", "crash", "Divide by zero on purpose to show the panic screen", 0, cmd_crash},
};
}  // namespace

const CommandGroup system_commands = {"System", commands, sizeof(commands) / sizeof(commands[0])};

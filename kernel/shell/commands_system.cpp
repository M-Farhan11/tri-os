// General commands.
#include "asmlib.h"
#include "console.h"
#include "cpu.h"
#include "ports.h"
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

const Command commands[] = {
    {"help", "help [command]", "List commands or explain one", 0, shell_help},
    {"clear", "clear", "Clear the screen", 0, cmd_clear},
    {"echo", "echo <text>", "Print text", 0, cmd_echo},
    {"about", "about", "Show version and project information", 0, cmd_about},
    {"color", "color [text] [background]", "List or set screen colors", 0, cmd_color},
    {"history", "history", "Show recent commands (also: up and down keys)", 0, cmd_history},
    {"uptime", "uptime", "Show the time since boot", 0, cmd_uptime},
    {"reboot", "reboot", "Restart the machine", 0, cmd_reboot},
    {"halt", "halt", "Power off", 0, cmd_halt},
    {"crash", "crash", "Divide by zero on purpose to show the panic screen", 0, cmd_crash},
};
}  // namespace

const CommandGroup system_commands = {"System", commands, sizeof(commands) / sizeof(commands[0])};

#include "shell.h"
#include "asmlib.h"
#include "console.h"
#include "keyboard.h"
#include "vga.h"

namespace {
const CommandGroup* const groups[] = {
    &system_commands,
    &asm_commands,
    &memory_commands,
    &file_commands,
    &task_commands,
};

// --- History: ring of the most recent lines ----------------------------------
constexpr int HISTORY_SIZE = 16;
char history[HISTORY_SIZE][SHELL_LINE_SIZE];
int history_total;  // lines ever stored; slot = number % HISTORY_SIZE

int history_first() { return history_total > HISTORY_SIZE ? history_total - HISTORY_SIZE : 0; }
const char* history_line(int number) { return history[number % HISTORY_SIZE]; }

void history_add(const char* line) {
    if (history_total > 0 && strcmp(history_line(history_total - 1), line) == 0) return;
    strcpy(history[history_total % HISTORY_SIZE], line);
    history_total++;
}

// --- Line editor ---------------------------------------------------------------
void replace_line(char* line, int& length, const char* text) {
    while (length > 0) {
        console_putc('\b');
        length--;
    }
    strcpy(line, text);
    length = static_cast<int>(strlen(line));
    console_write(line);
}

void read_line(char* line) {
    int length = 0;
    int selected = history_total;  // one past the newest = the line being typed
    line[0] = '\0';
    for (;;) {
        int key = keyboard_read();
        if (key == '\n') {
            console_putc('\n');
            return;
        }
        if (key == '\b') {
            if (length > 0) {
                line[--length] = '\0';
                console_putc('\b');
            }
        } else if (key == KEY_UP) {
            if (selected > history_first()) replace_line(line, length, history_line(--selected));
        } else if (key == KEY_DOWN) {
            if (selected < history_total) {
                selected++;
                replace_line(line, length, selected == history_total ? "" : history_line(selected));
            }
        } else if (key >= ' ' && key < 0x7F && length < SHELL_LINE_SIZE - 1) {
            line[length++] = static_cast<char>(key);
            line[length] = '\0';
            console_putc(static_cast<char>(key));
        }
    }
}

// --- Parsing and dispatch --------------------------------------------------------
// Splits on spaces. words is a copy of line that gets cut into pieces, so line
// itself stays intact for Args::rest().
void parse(const char* line, char* words, Args& args) {
    strcpy(words, line);
    args.count = 0;
    args.line = line;
    int i = 0;
    for (;;) {
        while (words[i] == ' ') i++;
        if (!words[i]) return;
        if (args.count == SHELL_MAX_ARGS) return;  // the rest is still in rest()
        args.offsets[args.count] = i;
        args.values[args.count++] = words + i;
        while (words[i] && words[i] != ' ') i++;
        if (!words[i]) return;
        words[i++] = '\0';
    }
}

const Command* find_command(const char* name) {
    for (const CommandGroup* group : groups) {
        for (int i = 0; i < group->count; i++) {
            if (strcmp(group->commands[i].name, name) == 0) return &group->commands[i];
        }
    }
    return nullptr;
}

void execute(const char* line) {
    char words[SHELL_LINE_SIZE];
    Args args;
    parse(line, words, args);
    if (args.count == 0) return;
    history_add(line);

    const Command* command = find_command(args.values[0]);
    if (!command) {
        kprintf("Unknown command: %s (type 'help')\n", args.values[0]);
    } else if (args.count - 1 < command->min_args) {
        kprintf("Usage: %s\n", command->usage);
    } else {
        command->handler(args);
    }
}

void print_prompt() {
    Color foreground = vga_foreground(), background = vga_background();
    vga_set_color(background == Color::LightGreen ? foreground : Color::LightGreen, background);
    console_write("trios> ");
    vga_set_color(foreground, background);
}
}  // namespace

void shell_help(const Args& args) {
    if (args.count > 1) {
        const Command* command = find_command(args.values[1]);
        if (command) kprintf("%s\n  Usage: %s\n", command->description, command->usage);
        else kprintf("Unknown command: %s\n", args.values[1]);
        return;
    }
    for (const CommandGroup* group : groups) {
        kprintf("%-9s", group->title);
        for (int i = 0; i < group->count; i++) kprintf(" %s", group->commands[i].name);
        kprintf("\n");
    }
    kprintf("Type 'help <command>' for details.\n");
}

void shell_history() {
    for (int i = history_first(); i < history_total; i++) kprintf("%4d  %s\n", i + 1, history_line(i));
}

void shell_run() {
    static char line[SHELL_LINE_SIZE];
    for (;;) {
        print_prompt();
        read_line(line);
        execute(line);
    }
}

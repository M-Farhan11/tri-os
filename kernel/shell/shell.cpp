#include "shell.h"
#include "asmlib.h"
#include "console.h"
#include "keyboard.h"
#include "ramfs.h"
#include "vga.h"

namespace {
const CommandGroup* const groups[] = {
    &system_commands,
    &asm_commands,
    &memory_commands,
    &file_commands,
    &task_commands,
    &sched_commands,
};

// --- History: ring of the most recent lines ----------------------------------
constexpr int HISTORY_SIZE = 16;
char history[HISTORY_SIZE][SHELL_LINE_SIZE];
int history_total;  // lines ever stored; slot = number % HISTORY_SIZE

int history_first() { return history_total > HISTORY_SIZE ? history_total - HISTORY_SIZE : 0; }
const char* history_line(int number) { return history[number % HISTORY_SIZE]; }

void history_add(const char* line) {
    if (history_total > 0 && strcmp(history_line(history_total - 1), line) == 0) return;
    shell_copy(history[history_total % HISTORY_SIZE], SHELL_LINE_SIZE, line);
    history_total++;
}

// --- Line editor ---------------------------------------------------------------
void replace_line(char* line, int& length, int& cursor, const char* text) {
    if (cursor < length) vga_move_cursor(length - cursor);
    while (length > 0) {
        console_putc('\b');
        length--;
    }
    shell_copy(line, SHELL_LINE_SIZE, text);
    length = static_cast<int>(strlen(line));
    cursor = length;
    console_write(line);
}

void redraw_vga_tail(const char* line, int start, int length, int move_back) {
    for (int i = start; i < length; i++) vga_putc(line[i]);
    if (move_back > 0) {
        vga_putc(' ');
        vga_move_cursor(-move_back);
    }
}

bool starts_with(const char* text, const char* prefix, int prefix_len) {
    for (int i = 0; i < prefix_len; i++) {
        if (text[i] != prefix[i]) return false;
    }
    return true;
}

void try_autocomplete(char* line, int& length, int& cursor) {
    if (cursor != length) return;  // complete when cursor is at the end of token
    int start = length;
    while (start > 0 && line[start - 1] != ' ') start--;
    int prefix_len = length - start;
    if (prefix_len == 0) return;

    bool has_space = false;
    for (int i = 0; i < start; i++) {
        if (line[i] != ' ') { has_space = true; break; }
    }

    const char* match = nullptr;
    int matches = 0;
    if (!has_space) {
        for (const CommandGroup* group : groups) {
            for (int i = 0; i < group->count; i++) {
                const char* name = group->commands[i].name;
                if (starts_with(name, line + start, prefix_len)) {
                    match = name;
                    matches++;
                }
            }
        }
    } else {
        for (int i = 0; i < FS_MAX_FILES; i++) {
            const File* file = fs_slot(i);
            if (file && starts_with(file->name, line + start, prefix_len)) {
                match = file->name;
                matches++;
            }
        }
    }

    if (matches != 1 || !match) return;
    const char* rest = match + prefix_len;
    while (*rest && length < SHELL_LINE_SIZE - 1) {
        line[length++] = *rest;
        console_putc(*rest);
        rest++;
    }
    if (!has_space && length < SHELL_LINE_SIZE - 1) {
        line[length++] = ' ';
        console_putc(' ');
    }
    line[length] = '\0';
    cursor = length;
}

void read_line(char* line) {
    int length = 0;
    int cursor = 0;
    int selected = history_total;  // one past the newest = the line being typed
    line[0] = '\0';
    for (;;) {
        int key = keyboard_read();
        if (key == '\n') {
            if (cursor < length) vga_move_cursor(length - cursor);
            console_putc('\n');
            return;
        }
        if (key == '\b') {
            if (cursor == 0) continue;
            if (cursor == length) {
                line[--length] = '\0';
                cursor = length;
                console_putc('\b');
            } else {
                vga_move_cursor(-1);
                for (int i = cursor - 1; i < length; i++) line[i] = line[i + 1];
                cursor--;
                length--;
                redraw_vga_tail(line, cursor, length, length - cursor + 1);
            }
        } else if (key == KEY_DELETE) {
            if (cursor < length) {
                for (int i = cursor; i < length; i++) line[i] = line[i + 1];
                length--;
                redraw_vga_tail(line, cursor, length, length - cursor + 1);
            }
        } else if (key == KEY_LEFT) {
            if (cursor > 0) {
                cursor--;
                vga_move_cursor(-1);
            }
        } else if (key == KEY_RIGHT) {
            if (cursor < length) {
                cursor++;
                vga_move_cursor(1);
            }
        } else if (key == KEY_HOME) {
            if (cursor > 0) {
                vga_move_cursor(-cursor);
                cursor = 0;
            }
        } else if (key == KEY_END) {
            if (cursor < length) {
                vga_move_cursor(length - cursor);
                cursor = length;
            }
        } else if (key == '\t') {
            try_autocomplete(line, length, cursor);
        } else if (key == KEY_UP) {
            if (selected > history_first()) replace_line(line, length, cursor, history_line(--selected));
        } else if (key == KEY_DOWN) {
            if (selected < history_total) {
                selected++;
                replace_line(line, length, cursor, selected == history_total ? "" : history_line(selected));
            }
        } else if (key >= ' ' && key < 0x7F && length < SHELL_LINE_SIZE - 1) {
            if (cursor == length) {
                line[length++] = static_cast<char>(key);
                line[length] = '\0';
                cursor = length;
                console_putc(static_cast<char>(key));
            } else {
                for (int i = length; i >= cursor; i--) line[i + 1] = line[i];
                line[cursor] = static_cast<char>(key);
                length++;
                cursor++;
                for (int i = cursor - 1; i < length; i++) vga_putc(line[i]);
                vga_move_cursor(-(length - cursor));
            }
        }
    }
}

// --- Parsing and dispatch --------------------------------------------------------
// Splits on spaces. words is a copy of line that gets cut into pieces, so line
// itself stays intact for Args::rest().
void parse(const char* line, char* words, Args& args) {
    shell_copy(words, SHELL_LINE_SIZE, line);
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

void shell_copy(char* dest, int dest_size, const char* src) {
    if (!dest || dest_size <= 0) return;
    int i = 0;
    if (src) {
        while (i < dest_size - 1 && src[i]) {
            dest[i] = src[i];
            i++;
        }
    }
    dest[i] = '\0';
}

void shell_exec_line(const char* line) { execute(line); }

const CommandGroup* const* shell_groups(int* out_count) {
    if (out_count) *out_count = static_cast<int>(sizeof(groups) / sizeof(groups[0]));
    return groups;
}

void shell_run() {
    static char line[SHELL_LINE_SIZE];
    for (;;) {
        print_prompt();
        read_line(line);
        execute(line);
    }
}

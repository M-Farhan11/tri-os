// Command-line shell.
//
// To add a command: write a handler in one of the kernel/shell/commands_*.cpp
// files and add a line to the table at the bottom of that file.
#pragma once

constexpr int SHELL_LINE_SIZE = 128;
constexpr int SHELL_MAX_ARGS = 16;

struct Args {
    int count;                          // includes the command name
    const char* values[SHELL_MAX_ARGS];  // values[0] is the command name
    int offsets[SHELL_MAX_ARGS];         // where each argument starts in line
    const char* line;                   // the line exactly as typed

    // Everything from argument n to the end of the line, spaces included.
    const char* rest(int n) const { return n < count ? line + offsets[n] : ""; }
};

struct Command {
    const char* name;
    const char* usage;
    const char* description;
    int min_args;  // not counting the name; the shell checks this
    void (*handler)(const Args& args);
};

struct CommandGroup {
    const char* title;
    const Command* commands;
    int count;
};

extern const CommandGroup system_commands;
extern const CommandGroup asm_commands;
extern const CommandGroup memory_commands;
extern const CommandGroup file_commands;
extern const CommandGroup task_commands;
extern const CommandGroup sched_commands;

void shell_run();  // never returns
void shell_exec_line(const char* line);
const CommandGroup* const* shell_groups(int* out_count);
void shell_help(const Args& args);
void shell_history();
void shell_copy(char* dest, int dest_size, const char* src);

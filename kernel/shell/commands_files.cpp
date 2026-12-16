// File commands.
#include "asmlib.h"
#include "console.h"
#include "ramfs.h"
#include "shell.h"

namespace {
void report_error(const char* name, FsStatus status) {
    if (status != FsStatus::Ok) kprintf("%s: %s\n", name, fs_message(status));
}

void cmd_ls(const Args&) {
    uint32_t count = 0, bytes = 0;
    for (int i = 0; i < FS_MAX_FILES; i++) {
        const File* file = fs_slot(i);
        if (!file) continue;
        kprintf("%6u  %s\n", file->size, file->name);
        count++;
        bytes += file->size;
    }
    kprintf("%u files, %u bytes\n", count, bytes);
}

void cmd_cat(const Args& args) {
    const File* file = fs_find(args.values[1]);
    if (!file) {
        report_error(args.values[1], FsStatus::NotFound);
        return;
    }
    for (uint32_t i = 0; i < file->size; i++) console_putc(file->data[i]);
}

// Each write or append stores one line of text.
void store_line(const Args& args, FsStatus (*store)(const char*, const char*, uint32_t)) {
    char text[SHELL_LINE_SIZE + 1];
    strcpy(text, args.rest(2));
    uint32_t length = strlen(text);
    text[length++] = '\n';
    report_error(args.values[1], store(args.values[1], text, length));
}

void cmd_write(const Args& args) { store_line(args, fs_write); }
void cmd_append(const Args& args) { store_line(args, fs_append); }
void cmd_rm(const Args& args) { report_error(args.values[1], fs_remove(args.values[1])); }

const Command commands[] = {
    {"ls", "ls", "List files and their sizes", 0, cmd_ls},
    {"cat", "cat <file>", "Print a file", 1, cmd_cat},
    {"write", "write <file> <text>", "Create or replace a file with one line", 2, cmd_write},
    {"append", "append <file> <text>", "Add a line to a file", 2, cmd_append},
    {"rm", "rm <file>", "Delete a file", 1, cmd_rm},
};
}  // namespace

const CommandGroup file_commands = {"Files", commands, sizeof(commands) / sizeof(commands[0])};

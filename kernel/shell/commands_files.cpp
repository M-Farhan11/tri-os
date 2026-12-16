// File commands.
#include "ata.h"
#include "asmlib.h"
#include "console.h"
#include "parse.h"
#include "ramfs.h"
#include "shell.h"

namespace {
void report_error(const char* name, FsStatus status) {
    if (status != FsStatus::Ok) kprintf("%s: %s\n", name, fs_message(status));
}

void cmd_ls(const Args&) {
    const char* cwd = fs_cwd();
    uint32_t cwd_len = strlen(cwd);
    uint32_t count = 0, bytes = 0;
    for (int i = 0; i < FS_MAX_FILES; i++) {
        const File* file = fs_slot(i);
        if (!file) continue;
        const char* display = nullptr;
        if (cwd_len == 0) {
            bool has_slash = false;
            for (const char* p = file->name; *p; p++) {
                if (*p == '/') { has_slash = true; break; }
            }
            if (!has_slash) display = file->name;
        } else if (memcmp(file->name, cwd, cwd_len) == 0 && file->name[cwd_len] == '/') {
            const char* rest = file->name + cwd_len + 1;
            bool nested = false;
            for (const char* p = rest; *p; p++) {
                if (*p == '/') { nested = true; break; }
            }
            if (!nested) display = rest;
        }
        if (!display) continue;
        if (file->is_dir) kprintf(" <DIR>  %s/\n", display);
        else kprintf("%6u  %s\n", file->size, display);
        count++;
        bytes += file->size;
    }
    kprintf("%u files, %u bytes\n", count, bytes);
}

// Every command that prints file contents goes through here, so ACLs apply to all of them.
const File* open_readable(const char* name) {
    const File* file = fs_find(name);
    FsStatus st = !file ? FsStatus::NotFound : file->is_dir ? FsStatus::IsDirectory
                : !fs_can_read(file) ? FsStatus::PermissionDenied : FsStatus::Ok;
    report_error(name, st);
    return st == FsStatus::Ok ? file : nullptr;
}

void cmd_cat(const Args& args) {
    const File* file = open_readable(args.values[1]);
    if (!file) return;
    for (uint32_t i = 0; i < file->size; i++) console_putc(file->data[i]);
}

// head/tail: lines [first, first + count) of a file. A last line without '\n' still counts.
void print_lines(const File* file, uint32_t first, uint32_t count) {
    uint32_t line = 0;
    for (uint32_t i = 0; i < file->size && line < first + count; i++) {
        if (line >= first) console_putc(file->data[i]);
        if (file->data[i] == '\n') line++;
    }
    if (file->size && file->data[file->size - 1] != '\n' && line >= first && line < first + count) console_putc('\n');
}

uint32_t count_lines(const File* file) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < file->size; i++) if (file->data[i] == '\n') n++;
    return n + (file->size && file->data[file->size - 1] != '\n' ? 1 : 0);
}

bool line_count_arg(const Args& args, uint32_t& n) {
    n = 10;
    if (args.count > 2 && (!parse_u32(args.values[2], n) || n == 0)) {
        kprintf("Line count must be a positive number\n");
        return false;
    }
    return true;
}

void cmd_head(const Args& args) {
    uint32_t n;
    const File* file = line_count_arg(args, n) ? open_readable(args.values[1]) : nullptr;
    if (file) print_lines(file, 0, n);
}

void cmd_tail(const Args& args) {
    uint32_t n;
    const File* file = line_count_arg(args, n) ? open_readable(args.values[1]) : nullptr;
    if (!file) return;
    uint32_t total = count_lines(file);
    print_lines(file, total > n ? total - n : 0, n);
}

void cmd_wc(const Args& args) {
    const File* file = open_readable(args.values[1]);
    if (!file) return;
    uint32_t words = 0;
    bool in_word = false;
    for (uint32_t i = 0; i < file->size; i++) {
        bool space = file->data[i] == ' ' || file->data[i] == '\n' || file->data[i] == '\t' || file->data[i] == '\r';
        if (!space && !in_word) words++;
        in_word = !space;
    }
    kprintf("%u lines, %u words, %u bytes  %s\n", count_lines(file), words, file->size, args.values[1]);
}

// find <text>: every path containing text, case-insensitive. Names are visible to ls anyway.
void cmd_find(const Args& args) {
    const char* want = args.values[1];
    uint32_t wlen = strlen(want), found = 0;
    for (int i = 0; i < FS_MAX_FILES; i++) {
        const File* file = fs_slot(i);
        if (!file) continue;
        uint32_t nlen = strlen(file->name);
        for (uint32_t s0 = 0; s0 + wlen <= nlen; s0++) {
            uint32_t k = 0;
            while (k < wlen && (file->name[s0 + k] | 0x20) == (want[k] | 0x20)) k++;
            if (k == wlen) {
                kprintf("/%s%s\n", file->name, file->is_dir ? "/" : "");
                found++;
                break;
            }
        }
    }
    if (!found) kprintf("No paths contain \"%s\"\n", want);
}

// Each write or append stores one line of text.
void store_line(const Args& args, FsStatus (*store)(const char*, const char*, uint32_t)) {
    char text[SHELL_LINE_SIZE + 1];
    shell_copy(text, SHELL_LINE_SIZE, args.rest(2));
    uint32_t length = strlen(text);
    text[length++] = '\n';
    report_error(args.values[1], store(args.values[1], text, length));
}

void cmd_write(const Args& args) { store_line(args, fs_write); }
void cmd_append(const Args& args) { store_line(args, fs_append); }
void cmd_rm(const Args& args) { report_error(args.values[1], fs_remove(args.values[1])); }
void cmd_cp(const Args& args) {
    FsStatus st = fs_copy(args.values[1], args.values[2]);
    report_error(st == FsStatus::NotFound ? args.values[1] : args.values[2], st);
}
void cmd_mv(const Args& args) {
    FsStatus st = fs_rename(args.values[1], args.values[2]);
    report_error(st == FsStatus::NotFound ? args.values[1] : args.values[2], st);
}

void cmd_touch(const Args& args) {
    if (fs_find(args.values[1])) return;
    report_error(args.values[1], fs_write(args.values[1], "", 0));
}

bool contains_substr(const char* line, uint32_t len, const char* needle, uint32_t nlen) {
    if (nlen == 0) return true;
    if (len < nlen) return false;
    for (uint32_t i = 0; i <= len - nlen; i++) {
        uint32_t j = 0;
        while (j < nlen && line[i + j] == needle[j]) j++;
        if (j == nlen) return true;
    }
    return false;
}

void cmd_grep(const Args& args) {
    const File* file = open_readable(args.values[2]);  // grep used to skip the ACL check
    if (!file) return;
    const char* needle = args.values[1];
    uint32_t nlen = strlen(needle);
    uint32_t start = 0;
    for (uint32_t i = 0; i <= file->size; i++) {
        if (i == file->size || file->data[i] == '\n') {
            uint32_t len = i - start;
            if (len > 0 && contains_substr(file->data + start, len, needle, nlen)) {
                for (uint32_t k = 0; k < len; k++) console_putc(file->data[start + k]);
                console_putc('\n');
            }
            start = i + 1;
        }
    }
}

void cmd_df(const Args&) {
    uint32_t count = 0, bytes = 0;
    for (int i = 0; i < FS_MAX_FILES; i++) {
        const File* file = fs_slot(i);
        if (!file) continue;
        count++;
        bytes += file->size;
    }
    kprintf("Files: %u / %d slots (%u bytes)\n", count, FS_MAX_FILES, bytes);
    if (ata_ready()) {
        kprintf("ATA disk: %u sectors (%u KB), FS persistent=%s (%u / %u sectors)\n",
                ata_sector_count(), ata_sector_count() / 2,
                fs_persistent() ? "yes" : "no",
                fs_disk_used_sectors(), fs_disk_total_sectors());
    } else {
        kprintf("ATA disk: not detected (RAM-only mode)\n");
    }
}

void cmd_mkdir(const Args& args) { report_error(args.values[1], fs_mkdir(args.values[1])); }
void cmd_rmdir(const Args& args) { report_error(args.values[1], fs_rmdir(args.values[1])); }
void cmd_cd(const Args& args) {
    const char* target = args.count > 1 ? args.values[1] : "/";
    report_error(target, fs_set_cwd(target));
}
void cmd_pwd(const Args&) { kprintf("/%s\n", fs_cwd()); }
void cmd_chmod(const Args& args) {
    uint32_t m = 0;
    if (!parse_u32(args.values[1], m) || m > 0xFF) {
        kprintf("Usage: chmod <hex_mode> <file>\n");
        return;
    }
    report_error(args.values[2], fs_chmod(args.values[2], static_cast<uint8_t>(m)));
}

const Command commands[] = {
    {"ls", "ls", "List files and folders in current directory", 0, cmd_ls},
    {"cat", "cat <file>", "Print a file", 1, cmd_cat},
    {"write", "write <file> <text>", "Create or replace a file with one line", 2, cmd_write},
    {"append", "append <file> <text>", "Add a line to a file", 2, cmd_append},
    {"rm", "rm <file>", "Delete a file", 1, cmd_rm},
    {"cp", "cp <src> <dst>", "Copy a file", 2, cmd_cp},
    {"mv", "mv <src> <dst>", "Rename a file", 2, cmd_mv},
    {"touch", "touch <file>", "Create an empty file if missing", 1, cmd_touch},
    {"grep", "grep <text> <file>", "Print matching lines from a file", 2, cmd_grep},
    {"head", "head <file> [lines]", "Print the first lines of a file (10)", 1, cmd_head},
    {"tail", "tail <file> [lines]", "Print the last lines of a file (10)", 1, cmd_tail},
    {"wc", "wc <file>", "Count lines, words and bytes", 1, cmd_wc},
    {"find", "find <text>", "List paths containing text", 1, cmd_find},
    {"mkdir", "mkdir <dir>", "Create a directory", 1, cmd_mkdir},
    {"rmdir", "rmdir <dir>", "Remove an empty directory", 1, cmd_rmdir},
    {"cd", "cd [dir]", "Change current directory", 0, cmd_cd},
    {"pwd", "pwd", "Print current directory", 0, cmd_pwd},
    {"chmod", "chmod <mode_hex> <path>", "Change file permissions", 2, cmd_chmod},
    {"df", "df", "Show file system and ATA disk usage", 0, cmd_df},
};
}  // namespace

const CommandGroup file_commands = {"Files", commands, sizeof(commands) / sizeof(commands[0])};

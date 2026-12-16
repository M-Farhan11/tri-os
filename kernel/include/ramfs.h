// Hierarchical persistent filesystem (TRFS v2 on ATA LBA 1024+, with RAM fallback).
#pragma once
#include <stdint.h>

constexpr int FS_MAX_FILES = 64;
constexpr uint32_t FS_MAX_NAME = 47;         // max normalized relative path length
constexpr uint32_t FS_MAX_SIZE = 64 * 1024;  // bytes per file

constexpr uint8_t FS_PERM_READ  = 0x04;
constexpr uint8_t FS_PERM_WRITE = 0x02;
// Mode byte: high nibble (0x40/0x20) = owner R/W, low nibble (0x04/0x02) = others R/W.
constexpr uint8_t FS_MODE_DEFAULT = 0x64;  // owner RW, others R (octal 064)
constexpr uint8_t FS_MODE_PUBLIC  = 0x66;  // RW all (octal 066)
constexpr uint8_t FS_MODE_PRIVATE = 0x60;  // owner RW only (octal 060)

struct File {
    char name[FS_MAX_NAME + 1];  // normalized path without leading '/'; empty = free slot
    char* data;
    uint32_t size;
    bool is_dir;
    uint8_t owner_uid;
    uint8_t mode;
    uint32_t mtime;  // packed YYYYMMDDHHMM or seconds
};

enum class FsStatus {
    Ok, NotFound, BadName, TooManyFiles, TooLarge, NoMemory,
    AlreadyExists, NoSpace, PermissionDenied, NotEmpty, IsDirectory
};

void fs_init();
FsStatus fs_write(const char* name, const char* data, uint32_t size);
FsStatus fs_append(const char* name, const char* data, uint32_t size);
FsStatus fs_write_as(const char* name, const char* data, uint32_t size, uint8_t uid, uint8_t mode);
FsStatus fs_append_as(const char* name, const char* data, uint32_t size, uint8_t uid, uint8_t mode);
FsStatus fs_remove(const char* name);
FsStatus fs_copy(const char* src, const char* dst);
FsStatus fs_rename(const char* src, const char* dst);
FsStatus fs_mkdir(const char* path);
FsStatus fs_rmdir(const char* path);
FsStatus fs_chmod(const char* path, uint8_t mode);
FsStatus fs_set_cwd(const char* path);
const char* fs_cwd();  // "" for "/", else e.g. "home/admin"
void fs_normalize(const char* input, char* out, int cap);
bool fs_can_read(const File* f);
bool fs_can_write(const File* f);
bool fs_sync();
bool fs_persistent();
uint32_t fs_disk_used_sectors();
uint32_t fs_disk_total_sectors();
const File* fs_find(const char* name);
const File* fs_slot(int index);
const char* fs_message(FsStatus status);

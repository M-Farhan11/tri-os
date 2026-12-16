// RAM file system: a flat list of named files kept on the heap. No directories,
// and everything is lost on reboot.
//
// Changes are safe between tasks, but a File pointer is only valid until that
// file changes. Today only the shell task uses files.
#pragma once
#include <stdint.h>

constexpr int FS_MAX_FILES = 32;
constexpr uint32_t FS_MAX_NAME = 23;         // characters
constexpr uint32_t FS_MAX_SIZE = 64 * 1024;  // bytes per file

struct File {
    char name[FS_MAX_NAME + 1];  // an empty name marks a free slot
    char* data;
    uint32_t size;
};

enum class FsStatus { Ok, NotFound, BadName, TooManyFiles, TooLarge, NoMemory };

void fs_init();
FsStatus fs_write(const char* name, const char* data, uint32_t size);   // create or replace
FsStatus fs_append(const char* name, const char* data, uint32_t size);  // create or extend
FsStatus fs_remove(const char* name);
const File* fs_find(const char* name);  // nullptr if missing
const File* fs_slot(int index);         // 0 to FS_MAX_FILES - 1, nullptr if the slot is free
const char* fs_message(FsStatus status);

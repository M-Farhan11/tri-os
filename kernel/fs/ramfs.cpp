#include "ramfs.h"
#include "asmlib.h"
#include "cpu.h"
#include "heap.h"

namespace {
File files[FS_MAX_FILES];

File* find(const char* name) {
    for (File& file : files) {
        if (file.name[0] && strcmp(file.name, name) == 0) return &file;
    }
    return nullptr;
}

// Replaces the content with `data`, or adds `data` after it when appending.
// The new buffer is complete before the old one is freed, so if anything fails
// the file is left as it was.
FsStatus store(const char* name, bool append, const char* data, uint32_t size) {
    InterruptLock lock;
    uint32_t length = strlen(name);
    if (length == 0 || length > FS_MAX_NAME) return FsStatus::BadName;

    File* file = find(name);
    uint32_t keep = append && file ? file->size : 0;
    if (size > FS_MAX_SIZE - keep) return FsStatus::TooLarge;

    if (!file) {
        for (File& slot : files) {
            if (!slot.name[0]) {
                file = &slot;
                break;
            }
        }
        if (!file) return FsStatus::TooManyFiles;
    }

    char* buffer = nullptr;
    if (keep + size > 0) {
        buffer = static_cast<char*>(kmalloc(keep + size));
        if (!buffer) return FsStatus::NoMemory;
        memcpy(buffer, file->data, keep);
        memcpy(buffer + keep, data, size);
    }
    kfree(file->data);
    file->data = buffer;
    file->size = keep + size;
    strcpy(file->name, name);
    return FsStatus::Ok;
}
}  // namespace

void fs_init() {
    static const char welcome[] =
        "Welcome to TriOS!\n"
        "This file lives in memory and disappears when you reboot.\n";
    fs_write("welcome.txt", welcome, sizeof(welcome) - 1);
}

FsStatus fs_write(const char* name, const char* data, uint32_t size) {
    return store(name, false, data, size);
}

FsStatus fs_append(const char* name, const char* data, uint32_t size) {
    return store(name, true, data, size);
}

FsStatus fs_remove(const char* name) {
    InterruptLock lock;
    File* file = find(name);
    if (!file) return FsStatus::NotFound;
    kfree(file->data);
    *file = {};
    return FsStatus::Ok;
}

const File* fs_find(const char* name) { return find(name); }

const File* fs_slot(int index) { return files[index].name[0] ? &files[index] : nullptr; }

const char* fs_message(FsStatus status) {
    switch (status) {
        case FsStatus::Ok: return "ok";
        case FsStatus::NotFound: return "file not found";
        case FsStatus::BadName: return "the name must be 1 to 23 characters";
        case FsStatus::TooManyFiles: return "too many files (limit 32)";
        case FsStatus::TooLarge: return "file too large (limit 64 KB)";
        case FsStatus::NoMemory: return "out of memory";
    }
    return "unknown error";
}

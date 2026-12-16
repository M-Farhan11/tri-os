#include "kstat.h"
#include "ramfs.h"
#include "asmlib.h"
#include "ata.h"
#include "auth.h"
#include "cpu.h"
#include "heap.h"
#include "rtc.h"
#include "shell.h"

namespace {
constexpr uint32_t TRFS_MAGIC = 0x53465254;  // "TRFS"
constexpr uint32_t TRFS_VERSION = 2;
constexpr uint32_t FS_SUPERBLOCK_LBA = 1024;
constexpr uint32_t FS_DIR_LBA = 1025;   // 8 sectors = 64 * 64-byte entries
constexpr uint32_t FS_DIR_SECTORS = 8;
constexpr uint32_t FS_DATA_LBA = FS_DIR_LBA + FS_DIR_SECTORS;  // 1033

struct [[gnu::packed]] Superblock {
    uint32_t magic;
    uint32_t version;
    uint32_t count;
    uint8_t reserved[500];
};
static_assert(sizeof(Superblock) == ATA_SECTOR_SIZE, "superblock must be 512 bytes");

struct [[gnu::packed]] DiskEntry {
    char name[FS_MAX_NAME + 1];  // 48 bytes
    uint32_t size;
    uint32_t start_lba;
    uint8_t is_dir;
    uint8_t owner_uid;
    uint8_t mode;
    uint8_t reserved;
    uint32_t mtime;
};
static_assert(sizeof(DiskEntry) == 64, "disk entry must be 64 bytes");

File files[FS_MAX_FILES];
char cwd[FS_MAX_NAME + 1] = "";
bool disk_backed = false;
uint32_t used_sectors = 0;

uint32_t pack_time() {
    DateTime dt = rtc_now();
    return (static_cast<uint32_t>(dt.year) << 20) | (static_cast<uint32_t>(dt.month) << 16) |
           (static_cast<uint32_t>(dt.day) << 11) | (static_cast<uint32_t>(dt.hour) << 6) | dt.minute;
}

File* find_exact(const char* norm) {
    if (!norm || !*norm) return nullptr;
    for (File& file : files) {
        if (file.name[0] && strcmp(file.name, norm) == 0) return &file;
    }
    return nullptr;
}

File* find_free_slot() {
    for (File& slot : files) {
        if (!slot.name[0]) return &slot;
    }
    return nullptr;
}

bool check_perm(const File* f, bool write) {
    if (!f) return true;
    uint8_t uid = auth_uid();
    if (uid == 0) return true;  // admin
    uint8_t bit = write ? FS_PERM_WRITE : FS_PERM_READ;
    bool ok = f->owner_uid == uid ? (f->mode & (bit << 4)) != 0 : (f->mode & bit) != 0;
    if (!ok) kstats.acl_denials++;
    return ok;
}

bool parent_dir_of(const char* norm, char* out, int cap) {
    int len = static_cast<int>(strlen(norm));
    int slash = -1;
    for (int i = len - 1; i >= 0; i--) {
        if (norm[i] == '/') { slash = i; break; }
    }
    if (slash < 0) {
        out[0] = '\0';
        return false;
    }
    int copy = slash < cap - 1 ? slash : cap - 1;
    memcpy(out, norm, static_cast<size_t>(copy));
    out[copy] = '\0';
    return true;
}

bool sync_locked() {
    if (!ata_ready() || ata_sector_count() <= FS_DATA_LBA) return false;

    DiskEntry dir[FS_MAX_FILES];
    memset(dir, 0, sizeof(dir));
    uint32_t next_lba = FS_DATA_LBA;
    uint32_t count = 0;
    uint8_t sector[ATA_SECTOR_SIZE];

    for (int i = 0; i < FS_MAX_FILES; i++) {
        if (!files[i].name[0]) continue;
        uint32_t sectors = files[i].is_dir ? 0 : (files[i].size + ATA_SECTOR_SIZE - 1) / ATA_SECTOR_SIZE;
        if (next_lba + sectors > ata_sector_count()) return false;

        shell_copy(dir[i].name, sizeof(dir[i].name), files[i].name);
        dir[i].size = files[i].is_dir ? 0 : files[i].size;
        dir[i].start_lba = next_lba;
        dir[i].is_dir = files[i].is_dir ? 1 : 0;
        dir[i].owner_uid = files[i].owner_uid;
        dir[i].mode = files[i].mode;
        dir[i].mtime = files[i].mtime;

        for (uint32_t s = 0; s < sectors; s++) {
            memset(sector, 0, sizeof(sector));
            uint32_t offset = s * ATA_SECTOR_SIZE;
            uint32_t chunk = files[i].size - offset;
            if (chunk > ATA_SECTOR_SIZE) chunk = ATA_SECTOR_SIZE;
            if (chunk > 0) memcpy(sector, files[i].data + offset, chunk);
            if (!ata_write(next_lba + s, sector)) return false;
        }
        next_lba += sectors;
        count++;
    }

    const uint8_t* dir_bytes = reinterpret_cast<const uint8_t*>(dir);
    for (uint32_t s = 0; s < FS_DIR_SECTORS; s++) {
        if (!ata_write(FS_DIR_LBA + s, dir_bytes + s * ATA_SECTOR_SIZE)) return false;
    }

    Superblock sb = {};
    sb.magic = TRFS_MAGIC;
    sb.version = TRFS_VERSION;
    sb.count = count;
    if (!ata_write(FS_SUPERBLOCK_LBA, &sb)) return false;

    used_sectors = next_lba - FS_SUPERBLOCK_LBA;
    disk_backed = true;
    return true;
}

bool load_from_disk() {
    if (!ata_ready() || ata_sector_count() <= FS_DATA_LBA) return false;
    Superblock sb = {};
    if (!ata_read(FS_SUPERBLOCK_LBA, &sb)) return false;
    if (sb.magic != TRFS_MAGIC || sb.version != TRFS_VERSION) return false;

    DiskEntry dir[FS_MAX_FILES];
    uint8_t* dir_bytes = reinterpret_cast<uint8_t*>(dir);
    for (uint32_t s = 0; s < FS_DIR_SECTORS; s++) {
        if (!ata_read(FS_DIR_LBA + s, dir_bytes + s * ATA_SECTOR_SIZE)) return false;
    }

    uint8_t sector[ATA_SECTOR_SIZE];
    uint32_t max_lba = FS_DATA_LBA;
    for (int i = 0; i < FS_MAX_FILES; i++) {
        if (!dir[i].name[0]) continue;
        dir[i].name[FS_MAX_NAME] = '\0';
        if (dir[i].is_dir) {
            shell_copy(files[i].name, sizeof(files[i].name), dir[i].name);
            files[i].is_dir = true;
            files[i].owner_uid = dir[i].owner_uid;
            files[i].mode = dir[i].mode ? dir[i].mode : FS_MODE_DEFAULT;
            files[i].mtime = dir[i].mtime;
            continue;
        }
        if (dir[i].size > FS_MAX_SIZE) continue;
        uint32_t sectors = (dir[i].size + ATA_SECTOR_SIZE - 1) / ATA_SECTOR_SIZE;
        if (dir[i].start_lba < FS_DATA_LBA || dir[i].start_lba + sectors > ata_sector_count()) continue;

        char* buffer = nullptr;
        if (dir[i].size > 0) {
            buffer = static_cast<char*>(kmalloc(dir[i].size));
            if (!buffer) break;
            for (uint32_t s = 0; s < sectors; s++) {
                if (!ata_read(dir[i].start_lba + s, sector)) {
                    kfree(buffer);
                    buffer = nullptr;
                    break;
                }
                uint32_t offset = s * ATA_SECTOR_SIZE;
                uint32_t chunk = dir[i].size - offset;
                if (chunk > ATA_SECTOR_SIZE) chunk = ATA_SECTOR_SIZE;
                memcpy(buffer + offset, sector, chunk);
            }
            if (!buffer) continue;
        }
        shell_copy(files[i].name, sizeof(files[i].name), dir[i].name);
        files[i].data = buffer;
        files[i].size = dir[i].size;
        files[i].is_dir = false;
        files[i].owner_uid = dir[i].owner_uid;
        files[i].mode = dir[i].mode ? dir[i].mode : FS_MODE_DEFAULT;
        files[i].mtime = dir[i].mtime;
        if (dir[i].start_lba + sectors > max_lba) max_lba = dir[i].start_lba + sectors;
    }
    used_sectors = max_lba - FS_SUPERBLOCK_LBA;
    disk_backed = true;
    return true;
}

FsStatus store_internal(const char* raw_name, bool append, const char* data, uint32_t size,
                        bool check_acl, uint8_t owner_uid, uint8_t default_mode) {
    InterruptLock lock;
    if (!raw_name || !*raw_name) return FsStatus::BadName;
    char norm[FS_MAX_NAME + 1];
    fs_normalize(raw_name, norm, sizeof(norm));
    uint32_t length = strlen(norm);
    if (length == 0 || length > FS_MAX_NAME) return FsStatus::BadName;
    if (strlen(raw_name) > FS_MAX_NAME && raw_name[0] != '/') return FsStatus::BadName;

    File* file = find_exact(norm);
    if (file && file->is_dir) return FsStatus::IsDirectory;
    if (check_acl && file && !check_perm(file, true)) {
        audit_log("PERM_DENIED_WRITE", norm);
        return FsStatus::PermissionDenied;
    }

    char parent[FS_MAX_NAME + 1];
    if (!file && parent_dir_of(norm, parent, sizeof(parent))) {
        File* pdir = find_exact(parent);
        if (!pdir || !pdir->is_dir) return FsStatus::NotFound;
        if (check_acl && !check_perm(pdir, true)) {
            audit_log("PERM_DENIED_DIR", parent);
            return FsStatus::PermissionDenied;
        }
    }

    uint32_t keep = append && file ? file->size : 0;
    if (size > FS_MAX_SIZE - keep) return FsStatus::TooLarge;

    if (!file) {
        file = find_free_slot();
        if (!file) return FsStatus::TooManyFiles;
    }

    uint32_t data_sectors_limit =
        (ata_ready() && ata_sector_count() > FS_DATA_LBA) ? (ata_sector_count() - FS_DATA_LBA) : 0;
    if (data_sectors_limit > 0) {
        uint32_t projected = 0;
        uint32_t new_sectors = (keep + size + ATA_SECTOR_SIZE - 1) / ATA_SECTOR_SIZE;
        for (const File& f : files) {
            if (!f.name[0] || f.is_dir || &f == file) continue;
            projected += (f.size + ATA_SECTOR_SIZE - 1) / ATA_SECTOR_SIZE;
        }
        if (projected + new_sectors > data_sectors_limit) return FsStatus::NoSpace;
    }

    char* buffer = nullptr;
    if (keep + size > 0) {
        buffer = static_cast<char*>(kmalloc(keep + size));
        if (!buffer) return FsStatus::NoMemory;
        memcpy(buffer, file->data, keep);
        memcpy(buffer + keep, data, size);
    }
    bool is_new = file->name[0] == '\0';
    kfree(file->data);
    file->data = buffer;
    file->size = keep + size;
    file->is_dir = false;
    if (is_new) {
        file->owner_uid = owner_uid;
        file->mode = default_mode;
    }
    file->mtime = pack_time();
    shell_copy(file->name, sizeof(file->name), norm);
    if (data_sectors_limit > 0 && !sync_locked()) return FsStatus::NoSpace;
    return FsStatus::Ok;
}
}  // namespace

void fs_normalize(const char* input, char* out, int cap) {
    if (!out || cap <= 0) return;
    char combined[128];
    int pos = 0;
    if (!input || !*input) {
        shell_copy(out, cap, cwd);
        return;
    }
    if (input[0] != '/' && cwd[0]) {
        for (int i = 0; cwd[i] && pos < 126; i++) combined[pos++] = cwd[i];
        combined[pos++] = '/';
    }
    for (int i = 0; input[i] && pos < 127; i++) combined[pos++] = input[i];
    combined[pos] = '\0';

    char parts[8][FS_MAX_NAME + 1];
    int depth = 0;
    int i = 0;
    while (combined[i]) {
        while (combined[i] == '/') i++;
        if (!combined[i]) break;
        char tok[FS_MAX_NAME + 1];
        int t = 0;
        while (combined[i] && combined[i] != '/') {
            if (t < static_cast<int>(FS_MAX_NAME)) tok[t++] = combined[i];
            i++;
        }
        tok[t] = '\0';
        if (strcmp(tok, ".") == 0) continue;
        if (strcmp(tok, "..") == 0) {
            if (depth > 0) depth--;
            continue;
        }
        if (depth < 8) shell_copy(parts[depth++], FS_MAX_NAME + 1, tok);
    }

    int out_pos = 0;
    for (int d = 0; d < depth; d++) {
        if (d > 0 && out_pos < cap - 1) out[out_pos++] = '/';
        for (int k = 0; parts[d][k] && out_pos < cap - 1; k++) out[out_pos++] = parts[d][k];
    }
    out[out_pos] = '\0';
}

void fs_init() {
    cwd[0] = '\0';
    if (load_from_disk()) return;
    static const char welcome[] =
        "Welcome to TriOS!\n"
        "Files are persisted to the disk image (LBA 1024+).\n";
    store_internal("welcome.txt", false, welcome, sizeof(welcome) - 1, false, 0, FS_MODE_PUBLIC);
}

FsStatus fs_write(const char* name, const char* data, uint32_t size) {
    return store_internal(name, false, data, size, true, auth_uid(),
                          auth_uid() == 0 ? FS_MODE_PUBLIC : FS_MODE_DEFAULT);
}

FsStatus fs_append(const char* name, const char* data, uint32_t size) {
    return store_internal(name, true, data, size, true, auth_uid(),
                          auth_uid() == 0 ? FS_MODE_PUBLIC : FS_MODE_DEFAULT);
}

FsStatus fs_write_as(const char* name, const char* data, uint32_t size, uint8_t uid, uint8_t mode) {
    return store_internal(name, false, data, size, false, uid, mode);
}

FsStatus fs_append_as(const char* name, const char* data, uint32_t size, uint8_t uid, uint8_t mode) {
    return store_internal(name, true, data, size, false, uid, mode);
}

FsStatus fs_remove(const char* name) {
    InterruptLock lock;
    char norm[FS_MAX_NAME + 1];
    fs_normalize(name, norm, sizeof(norm));
    File* file = find_exact(norm);
    if (!file) return FsStatus::NotFound;
    if (file->is_dir) return FsStatus::IsDirectory;
    if (!check_perm(file, true)) {
        audit_log("PERM_DENIED_RM", norm);
        return FsStatus::PermissionDenied;
    }
    kfree(file->data);
    *file = {};
    sync_locked();
    return FsStatus::Ok;
}

FsStatus fs_copy(const char* src, const char* dst) {
    InterruptLock lock;
    char norm_src[FS_MAX_NAME + 1], norm_dst[FS_MAX_NAME + 1];
    fs_normalize(src, norm_src, sizeof(norm_src));
    fs_normalize(dst, norm_dst, sizeof(norm_dst));
    if (!norm_dst[0]) return FsStatus::BadName;
    File* source = find_exact(norm_src);
    if (!source) return FsStatus::NotFound;
    if (source->is_dir) return FsStatus::IsDirectory;
    if (!check_perm(source, false)) return FsStatus::PermissionDenied;
    if (strcmp(norm_src, norm_dst) == 0) return FsStatus::Ok;
    return fs_write(norm_dst, source->data, source->size);
}

FsStatus fs_rename(const char* src, const char* dst) {
    InterruptLock lock;
    char norm_src[FS_MAX_NAME + 1], norm_dst[FS_MAX_NAME + 1];
    fs_normalize(src, norm_src, sizeof(norm_src));
    fs_normalize(dst, norm_dst, sizeof(norm_dst));
    if (!norm_dst[0]) return FsStatus::BadName;
    File* source = find_exact(norm_src);
    if (!source) return FsStatus::NotFound;
    if (source->is_dir) return FsStatus::IsDirectory;
    if (!check_perm(source, true)) return FsStatus::PermissionDenied;
    if (strcmp(norm_src, norm_dst) == 0) return FsStatus::Ok;
    if (find_exact(norm_dst)) return FsStatus::AlreadyExists;
    shell_copy(source->name, sizeof(source->name), norm_dst);
    source->mtime = pack_time();
    sync_locked();
    return FsStatus::Ok;
}

FsStatus fs_mkdir(const char* path) {
    InterruptLock lock;
    char norm[FS_MAX_NAME + 1];
    fs_normalize(path, norm, sizeof(norm));
    if (!norm[0]) return FsStatus::BadName;
    if (find_exact(norm)) return FsStatus::AlreadyExists;
    char parent[FS_MAX_NAME + 1];
    if (parent_dir_of(norm, parent, sizeof(parent))) {
        File* p = find_exact(parent);
        if (!p || !p->is_dir) return FsStatus::NotFound;
        if (!check_perm(p, true)) return FsStatus::PermissionDenied;
    }
    File* slot = find_free_slot();
    if (!slot) return FsStatus::TooManyFiles;
    *slot = {};
    shell_copy(slot->name, sizeof(slot->name), norm);
    slot->is_dir = true;
    slot->owner_uid = auth_uid();
    slot->mode = FS_MODE_PUBLIC;
    slot->mtime = pack_time();
    sync_locked();
    return FsStatus::Ok;
}

FsStatus fs_rmdir(const char* path) {
    InterruptLock lock;
    char norm[FS_MAX_NAME + 1];
    fs_normalize(path, norm, sizeof(norm));
    File* dir = find_exact(norm);
    if (!dir || !dir->is_dir) return FsStatus::NotFound;
    if (!check_perm(dir, true)) return FsStatus::PermissionDenied;
    uint32_t prefix_len = strlen(norm);
    for (const File& f : files) {
        if (!f.name[0] || &f == dir) continue;
        if (memcmp(f.name, norm, prefix_len) == 0 && f.name[prefix_len] == '/') {
            return FsStatus::NotEmpty;
        }
    }
    *dir = {};
    sync_locked();
    return FsStatus::Ok;
}

FsStatus fs_chmod(const char* path, uint8_t mode) {
    InterruptLock lock;
    char norm[FS_MAX_NAME + 1];
    fs_normalize(path, norm, sizeof(norm));
    File* file = find_exact(norm);
    if (!file) return FsStatus::NotFound;
    if (auth_uid() != 0 && file->owner_uid != auth_uid()) return FsStatus::PermissionDenied;
    file->mode = mode;
    sync_locked();
    return FsStatus::Ok;
}

FsStatus fs_set_cwd(const char* path) {
    char norm[FS_MAX_NAME + 1];
    fs_normalize(path, norm, sizeof(norm));
    if (!norm[0]) {
        cwd[0] = '\0';
        return FsStatus::Ok;
    }
    const File* dir = find_exact(norm);
    if (!dir || !dir->is_dir) return FsStatus::NotFound;
    shell_copy(cwd, sizeof(cwd), norm);
    return FsStatus::Ok;
}

const char* fs_cwd() { return cwd; }
bool fs_can_read(const File* f) { return check_perm(f, false); }
bool fs_can_write(const File* f) { return check_perm(f, true); }
bool fs_sync() { InterruptLock lock; return sync_locked(); }
bool fs_persistent() { return disk_backed; }
uint32_t fs_disk_used_sectors() { return used_sectors; }
uint32_t fs_disk_total_sectors() {
    return ata_sector_count() > FS_SUPERBLOCK_LBA ? ata_sector_count() - FS_SUPERBLOCK_LBA : 0;
}

const File* fs_find(const char* name) {
    char norm[FS_MAX_NAME + 1];
    fs_normalize(name, norm, sizeof(norm));
    return find_exact(norm);
}

const File* fs_slot(int index) {
    if (index < 0 || index >= FS_MAX_FILES) return nullptr;
    return files[index].name[0] ? &files[index] : nullptr;
}

const char* fs_message(FsStatus status) {
    switch (status) {
        case FsStatus::Ok: return "ok";
        case FsStatus::NotFound: return "file not found";
        case FsStatus::BadName: return "the name must be 1 to 47 characters";
        case FsStatus::TooManyFiles: return "too many files (limit 64)";
        case FsStatus::TooLarge: return "file too large (limit 64 KB)";
        case FsStatus::NoMemory: return "out of memory";
        case FsStatus::AlreadyExists: return "destination file already exists";
        case FsStatus::NoSpace: return "disk space exhausted";
        case FsStatus::PermissionDenied: return "permission denied";
        case FsStatus::NotEmpty: return "directory not empty";
        case FsStatus::IsDirectory: return "target is a directory";
    }
    return "unknown error";
}

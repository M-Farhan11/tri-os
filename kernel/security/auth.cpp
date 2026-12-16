#include "auth.h"
#include "asmlib.h"
#include "ramfs.h"
#include "rtc.h"
#include "sha256.h"
#include "shell.h"
#include "timer.h"

namespace {
constexpr uint32_t PBKDF2_ITERS = 1000;
constexpr const char* USERS_FILE = "system/users.db";
constexpr const char* AUDIT_FILE = "system/audit.log";

UserAccount users[AUTH_MAX_USERS];
bool logged_in = false;
bool locked = false;
int active_idx = -1;
uint32_t prng_state = 0x5452494Fu;

void next_salt(uint8_t salt[16]) {
    prng_state ^= timer_ticks() + 0x9E3779B9u;
    for (int i = 0; i < 16; i++) {
        prng_state = prng_state * 1664525u + 1013904223u;
        salt[i] = static_cast<uint8_t>(prng_state >> 24);
    }
}

void hash_password(const char* password, const uint8_t salt[16], uint8_t out[32]) {
    pbkdf2_sha256(reinterpret_cast<const uint8_t*>(password), strlen(password),
                  salt, 16, PBKDF2_ITERS, out);
}

int find_user(const char* username) {
    if (!username) return -1;
    for (int i = 0; i < AUTH_MAX_USERS; i++) {
        if (users[i].used && strcmp(users[i].username, username) == 0) return i;
    }
    return -1;
}

void save_users() {
    fs_mkdir("system");
    fs_write_as("system/users.db", reinterpret_cast<const char*>(users), sizeof(users), 0, FS_MODE_PRIVATE);
}

void append_num(char* buf, int& pos, int cap, uint32_t v, int width) {
    char tmp[12];
    int n = 0;
    do { tmp[n++] = static_cast<char>('0' + (v % 10)); v /= 10; } while (v && n < 12);
    while (n < width && n < 12) tmp[n++] = '0';
    while (n > 0 && pos < cap - 1) buf[pos++] = tmp[--n];
}

void append_str(char* buf, int& pos, int cap, const char* s) {
    while (s && *s && pos < cap - 1) buf[pos++] = *s++;
}
}  // namespace

void audit_log(const char* event, const char* detail) {
    char line[128];
    int pos = 0;
    DateTime dt = rtc_now();
    append_num(line, pos, 128, dt.year, 4); line[pos++] = '-';
    append_num(line, pos, 128, dt.month, 2); line[pos++] = '-';
    append_num(line, pos, 128, dt.day, 2); line[pos++] = ' ';
    append_num(line, pos, 128, dt.hour, 2); line[pos++] = ':';
    append_num(line, pos, 128, dt.minute, 2); line[pos++] = ':';
    append_num(line, pos, 128, dt.second, 2);
    append_str(line, pos, 128, " [");
    append_str(line, pos, 128, auth_username());
    append_str(line, pos, 128, "] ");
    append_str(line, pos, 128, event);
    if (detail && *detail) {
        append_str(line, pos, 128, ": ");
        append_str(line, pos, 128, detail);
    }
    line[pos++] = '\n';
    line[pos] = '\0';

    fs_mkdir("system");
    const File* f = fs_find(AUDIT_FILE);
    if (f && f->size > 4096) {
        // Keep audit log bounded within 64 KB cap by keeping the newest half.
        uint32_t half = f->size / 2;
        fs_write_as(AUDIT_FILE, f->data + half, f->size - half, 0, FS_MODE_PRIVATE);
    }
    fs_append_as(AUDIT_FILE, line, static_cast<uint32_t>(pos), 0, FS_MODE_PRIVATE);
}

const char* audit_read_all() {
    if (logged_in && !auth_is_admin()) {
        return "Restricted: Administrator privileges required.\n";
    }
    const File* f = fs_find(AUDIT_FILE);
    return (f && f->data) ? f->data : "";
}

void auth_init() {
    memset(users, 0, sizeof(users));
    logged_in = false;
    locked = false;
    active_idx = -1;

    const File* f = fs_find(USERS_FILE);
    if (f && f->size == sizeof(users) && f->data) {
        memcpy(users, f->data, sizeof(users));
        return;
    }

    // Seed default accounts in memory (persisted when users/audit are modified).
    users[0].used = true;
    users[0].uid = 0;
    users[0].is_admin = true;
    shell_copy(users[0].username, AUTH_NAME_LEN, "admin");
    next_salt(users[0].salt);
    hash_password("trios", users[0].salt, users[0].hash);

    users[1].used = true;
    users[1].uid = 1;
    users[1].is_admin = false;
    shell_copy(users[1].username, AUTH_NAME_LEN, "guest");
    next_salt(users[1].salt);
    hash_password("guest", users[1].salt, users[1].hash);
}

LoginResult auth_login(const char* username, const char* password, uint32_t* out_wait_sec) {
    int idx = find_user(username);
    if (idx < 0 || !password) {
        audit_log("LOGIN_FAIL", username ? username : "(null)");
        return LoginResult::BadCredentials;
    }
    UserAccount& u = users[idx];
    uint32_t now = timer_ticks();
    if (u.lockout_until_tick && static_cast<int32_t>(now - u.lockout_until_tick) < 0) {
        if (out_wait_sec) *out_wait_sec = (u.lockout_until_tick - now + TIMER_HZ - 1) / TIMER_HZ;
        audit_log("LOGIN_THROTTLED", u.username);
        return LoginResult::Throttled;
    }

    uint8_t candidate[32];
    hash_password(password, u.salt, candidate);
    if (!ct_equal(candidate, u.hash, 32)) {
        u.failed_attempts++;
        if (u.failed_attempts >= 3) {
            uint32_t secs = 5u << (u.failed_attempts > 5 ? 2 : u.failed_attempts - 3);
            u.lockout_until_tick = now + secs * TIMER_HZ;
            if (out_wait_sec) *out_wait_sec = secs;
            save_users();
            audit_log("LOGIN_THROTTLED", u.username);
            return LoginResult::Throttled;
        }
        save_users();
        audit_log("LOGIN_FAIL", u.username);
        return LoginResult::BadCredentials;
    }

    u.failed_attempts = 0;
    u.lockout_until_tick = 0;
    active_idx = idx;
    logged_in = true;
    locked = false;
    save_users();
    audit_log("LOGIN_OK", u.username);
    return LoginResult::Ok;
}

void auth_logout() {
    if (logged_in) audit_log("LOGOUT", auth_username());
    logged_in = false;
    locked = false;
    active_idx = -1;
}

void auth_lock() {
    if (!logged_in) return;
    locked = true;
    audit_log("SESSION_LOCKED", auth_username());
}

bool auth_unlock(const char* password, uint32_t* out_wait_sec) {
    if (!logged_in || active_idx < 0) return false;
    LoginResult res = auth_login(users[active_idx].username, password, out_wait_sec);
    if (res == LoginResult::Ok) {
        locked = false;
        audit_log("SESSION_UNLOCKED", auth_username());
        return true;
    }
    return false;
}

bool auth_is_logged_in() { return logged_in; }
bool auth_is_locked() { return locked; }
uint8_t auth_uid() { return (logged_in && active_idx >= 0) ? users[active_idx].uid : 0; }
bool auth_is_admin() { return !logged_in || (active_idx >= 0 && users[active_idx].is_admin); }
const char* auth_username() { return (logged_in && active_idx >= 0) ? users[active_idx].username : "kernel"; }

int auth_user_count() {
    int n = 0;
    for (const UserAccount& u : users) if (u.used) n++;
    return n;
}

const UserAccount* auth_user_at(int index) {
    if (index < 0 || index >= AUTH_MAX_USERS || !users[index].used) return nullptr;
    return &users[index];
}

bool auth_create_user(const char* username, const char* password, bool is_admin) {
    if (!auth_is_admin() || !username || !*username || !password || !*password) return false;
    if (strlen(username) >= AUTH_NAME_LEN || find_user(username) >= 0) return false;
    for (int i = 0; i < AUTH_MAX_USERS; i++) {
        if (!users[i].used) {
            users[i] = {};
            users[i].used = true;
            users[i].uid = static_cast<uint8_t>(i);
            users[i].is_admin = is_admin;
            shell_copy(users[i].username, AUTH_NAME_LEN, username);
            next_salt(users[i].salt);
            hash_password(password, users[i].salt, users[i].hash);
            save_users();
            audit_log("USER_CREATED", username);
            return true;
        }
    }
    return false;
}

bool auth_change_password(const char* username, const char* new_password) {
    int idx = find_user(username);
    if (idx < 0 || !new_password || !*new_password) return false;
    if (!auth_is_admin() && idx != active_idx) return false;
    next_salt(users[idx].salt);
    hash_password(new_password, users[idx].salt, users[idx].hash);
    save_users();
    audit_log("PASSWORD_CHANGED", username);
    return true;
}

bool auth_delete_user(const char* username) {
    int idx = find_user(username);
    if (!auth_is_admin() || idx <= 0 || idx == active_idx) return false;
    users[idx] = {};
    save_users();
    audit_log("USER_DELETED", username);
    return true;
}

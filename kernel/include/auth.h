// User authentication, session locking, throttling, and persistent security audit log.
#pragma once
#include <stdint.h>

constexpr int AUTH_MAX_USERS = 8;
constexpr int AUTH_NAME_LEN  = 24;

struct UserAccount {
    bool used;
    uint8_t uid;
    bool is_admin;
    char username[AUTH_NAME_LEN];
    uint8_t salt[16];
    uint8_t hash[32];
    uint8_t failed_attempts;
    uint32_t lockout_until_tick;
};

enum class LoginResult { Ok, BadCredentials, Throttled };

void auth_init();
LoginResult auth_login(const char* username, const char* password, uint32_t* out_wait_sec = nullptr);
void auth_logout();
void auth_lock();
bool auth_unlock(const char* password, uint32_t* out_wait_sec = nullptr);
bool auth_is_logged_in();
bool auth_is_locked();
uint8_t auth_uid();
bool auth_is_admin();
const char* auth_username();
int auth_user_count();
const UserAccount* auth_user_at(int index);
bool auth_create_user(const char* username, const char* password, bool is_admin);
bool auth_change_password(const char* username, const char* new_password);
bool auth_delete_user(const char* username);

void audit_log(const char* event, const char* detail);
const char* audit_read_all();

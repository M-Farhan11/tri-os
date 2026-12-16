// Clipboard service. Apps go through clip_copy()/clip_paste() with their AppId: only the focused
// window's app may read the clipboard, and only desktop UI reads the history. Text that looks like
// a secret is never added to history and is wiped from the clipboard after 30 s.
#pragma once
#include "desktop.h"

constexpr int CLIP_TEXT = 128;

void clip_copy(AppId owner, const char* text);
const char* clip_paste(AppId requester);  // nullptr when the requester is not the focused app
int clip_history_count();
const char* clip_history_at(int i);       // newest first; desktop clipboard panel only
void clip_restore(int i);
int clip_retention();                     // entries kept: 0 (off), 5, 10
void clip_set_retention(int n);
void clip_clear_history();
void clip_tick();                         // expires sensitive clipboard content

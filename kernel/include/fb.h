// Bochs VBE / QEMU std VGA linear framebuffer driver (double-buffered).
#pragma once
#include <stdint.h>

constexpr int FB_MAX_WIDTH  = 1024;
constexpr int FB_MAX_HEIGHT = 768;

bool fb_init(int width = 1024, int height = 768);
void fb_shutdown();
bool fb_active();
int fb_width();
int fb_height();
uint32_t* fb_backbuffer();
uint32_t fb_phys_addr();
void fb_present();  // copies backbuffer to video LFB
void fb_present_rect(int x, int y, int w, int h);

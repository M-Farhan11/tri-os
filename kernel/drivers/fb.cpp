#include "fb.h"
#include "asmlib.h"
#include "pci.h"
#include "pmm.h"
#include "ports.h"
#include "vmm.h"

namespace {
constexpr uint16_t VBE_INDEX = 0x01CE;
constexpr uint16_t VBE_DATA  = 0x01CF;
constexpr uint16_t BGA_ID    = 0;
constexpr uint16_t BGA_XRES  = 1;
constexpr uint16_t BGA_YRES  = 2;
constexpr uint16_t BGA_BPP   = 3;
constexpr uint16_t BGA_EN    = 4;

constexpr uint32_t FB_LFB_VIRT  = 0xF0000000;
constexpr uint32_t FB_BACK_VIRT = 0xF1000000;

bool active = false;
int cur_w = 0, cur_h = 0;
uint32_t lfb_phys = 0;
uint32_t* lfb = reinterpret_cast<uint32_t*>(FB_LFB_VIRT);
uint32_t* back = reinterpret_cast<uint32_t*>(FB_BACK_VIRT);

uint16_t bga_read(uint16_t reg) {
    outw(VBE_INDEX, reg);
    return inw(VBE_DATA);
}

void bga_write(uint16_t reg, uint16_t val) {
    outw(VBE_INDEX, reg);
    outw(VBE_DATA, val);
}
}  // namespace

bool fb_init(int width, int height) {
    if (width <= 0 || width > FB_MAX_WIDTH || height <= 0 || height > FB_MAX_HEIGHT) return false;
    uint16_t id = bga_read(BGA_ID);
    if (id < 0xB0C0 || id > 0xB0C6) return false;

    PciDevice vga = {};
    if (!pci_find_device(0x1234, 0x1111, &vga)) return false;
    uint32_t phys = vga.bar0 & ~0xFu;
    if (!phys) return false;

    uint32_t bytes = static_cast<uint32_t>(width) * static_cast<uint32_t>(height) * 4u;
    uint32_t pages = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;

    for (uint32_t i = 0; i < pages; i++) {
        uint32_t off = i * PAGE_SIZE;
        if (!vmm_map(FB_LFB_VIRT + off, phys + off, PAGE_PRESENT | PAGE_WRITE)) return false;
        if (!vmm_is_mapped(FB_BACK_VIRT + off)) {
            uint32_t frame = pmm_alloc();
            if (!frame || !vmm_map(FB_BACK_VIRT + off, frame, PAGE_PRESENT | PAGE_WRITE)) return false;
        }
    }

    bga_write(BGA_EN, 0x00);
    bga_write(BGA_XRES, static_cast<uint16_t>(width));
    bga_write(BGA_YRES, static_cast<uint16_t>(height));
    bga_write(BGA_BPP, 32);
    bga_write(BGA_EN, 0x01 | 0x40);  // enable + linear framebuffer

    cur_w = width;
    cur_h = height;
    lfb_phys = phys;
    active = true;
    memset(back, 0, bytes);
    fb_present();
    return true;
}

bool fb_active() { return active; }

void fb_shutdown() {
    if (!active) return;
    bga_write(BGA_EN, 0x00);
    active = false;
}
int fb_width() { return cur_w; }
int fb_height() { return cur_h; }
uint32_t* fb_backbuffer() { return back; }
uint32_t fb_phys_addr() { return lfb_phys; }

void fb_present() {
    if (!active) return;
    fast_blit_rgba32(lfb, back, static_cast<uint32_t>(cur_w) * static_cast<uint32_t>(cur_h));
}

void fb_present_rect(int x, int y, int w, int h) {
    if (!active) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > cur_w) w = cur_w - x;
    if (y + h > cur_h) h = cur_h - y;
    if (w <= 0 || h <= 0) return;
    for (int row = y; row < y + h; row++) {
        uint32_t off = static_cast<uint32_t>(row * cur_w + x);
        fast_blit_rgba32(lfb + off, back + off, static_cast<uint32_t>(w));
    }
}

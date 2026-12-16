// Intel 82540EM (e1000) PCI Gigabit Ethernet NIC driver.
#pragma once
#include <stdint.h>

bool e1000_init();
bool e1000_ready();
bool e1000_link_up();
void e1000_mac(uint8_t out[6]);
bool e1000_send(const void* data, uint16_t len);
int e1000_recv(void* out, uint16_t cap);  // returns bytes received, or 0

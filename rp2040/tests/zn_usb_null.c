/* machboot supervisor: the USB side of src/znet.c for tests that do not
   look at it (test_xlink, test_sv, test_systems) */
#include "znet.h"
int zn_usb_can_xmit(uint16_t n) { (void)n; return 1; }
void zn_usb_xmit(const uint8_t *f, uint16_t n) { (void)f; (void)n; }
void zn_usb_renew(void) { }
void zn_usb_link(int up) { (void)up; }

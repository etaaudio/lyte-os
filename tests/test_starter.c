/* The interrupts by source, from a Pi 4's list. SPDX-License-Identifier: MIT */
#define main starter_main
#include "../init/starter.c"
#undef main
#undef NDEBUG
#include <assert.h>

int main(void)
{
    char b[] = "           CPU0       CPU1       \n"
               " 11:       1000          5 GICv2  30 Level     arch_timer\n"
               " 34:        300          0 BRCM STB PCIe MSI 524288 Edge      xhci_hcd\n"
               " 40:         10          0 GICv2 189 Level     eth0\n"
               " 41:          7          0 GICv2 190 Level     eth0\n"
               "IPI0:         2          3  Rescheduling interrupts\n"
               "Err:          9\n";
    source s[SOURCES];
    sources(b, s);
    assert(!strcmp(s[0].name, "arch_timer") && s[0].n == 1005 && !strcmp(s[1].name, "xhci_hcd") && s[1].n == 300);
    assert(!strcmp(s[2].name, "eth0") && s[2].n == 17 && !strcmp(s[3].name, "IPI0") && s[3].n == 5 && !s[4].name[0]);
    assert(sound_core == 8);
    puts("ok interrupts by source");

    double t = 100;
    assert(!usb_gone(false, true, 1) && !usb_gone(false, false, 60));   /* no such hub: never */
    for (; t < 200; t++) assert(!usb_gone(true, true, t));               /* plays */
    for (; t < 205; t++) assert(!usb_gone(true, false, t));              /* the receiver is stuck: the last report was at 199 */
    for (; t < 208; t++) assert(!usb_gone(false, t == 206, t));          /* the hub goes too; a new receiver's report changes nothing */
    assert(usb_gone(false, false, 208));                                 /* 9 s after the loss */
    assert(!usb_gone(true, false, 208) && !usb_gone(true, true, 209));   /* it came back */
    for (t = 210; t < 218; t++) assert(!usb_gone(false, false, t));
    assert(usb_gone(false, false, 218));
    for (t = 300; t < 900; t++) assert(!usb_gone(true, true, t));        /* no DAC for long, but the chip is fine */
    puts("ok USB chip gone: starts again after 9 s");
}

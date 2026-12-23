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
}

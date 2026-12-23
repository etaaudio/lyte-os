/* SPDX-License-Identifier: MIT */
#include "../rx/settings.h"
#undef NDEBUG
#include <assert.h>

int main(void)
{
    settings s;
    assert(settings_parse(&s, "") == 0 && !strcmp(s.name, "Lyte-OS") && s.buffer_ms == 20 && !s.test[0]);
    assert(settings_parse(&s, "a=1 lyte.name=Desk-2 lyte.buffer_ms=30 maxcpus=1 lyte.test=tone\n") == 0);
    assert(!strcmp(s.name, "Desk-2") && s.buffer_ms == 30 && !strcmp(s.test, "tone"));
    assert(settings_parse(&s, "lyte.buffer_ms=0.75 lyte.fast=1") == 0 && s.fast && s.buffer_us == 750);
    assert(settings_parse(&s, "lyte.fast=1") == 0 && s.buffer_us == 20000 && settings_parse(&s, "lyte.fast=1 lyte.buffer_ms=0.4") == 1 && s.buffer_us == 20000);
    const char *bad[] = { "lyte.buffer_ms=0.75", "lyte.buffer_ms=12.5", "lyte.fast=2", "lyte.buffer_ms=9", "lyte.buffer_ms=501", "lyte.buffer_ms=", "lyte.buffer_ms=-30", "lyte.buffer_ms=20x",
        "lyte.buffer_ms=99999999999999999999", "lyte.name=", "lyte.name=a/b", "lyte.name=\"Living",
        "lyte.name=abcdefghijklmnopqrstuvwxyz1234567", "lyte.test=abcdefghijkl",
        "lyte.name=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
        assert(settings_parse(&s, bad[i]) == 1 && !strcmp(s.name, "Lyte-OS") && s.buffer_ms == 20 && !s.test[0]);
    assert(settings_parse(&s, "lyte.name=abcdefghijklmnopqrstuvwxyz123456") == 0 && strlen(s.name) == 32);
    puts("ok settings");
}

/* The owner's settings, from the kernel's start line. No system calls, so it is tested on the Mac.
 * SPDX-License-Identifier: MIT */
#ifndef LYTE_SETTINGS_H
#define LYTE_SETTINGS_H
#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char name[33]; unsigned buffer_ms, buffer_us; bool fast; char test[12]; } settings;   /* buffer_us goes with fast */

/* Fills in *s, defaults first. Returns how many bad values were ignored. */
static inline int settings_parse(settings *s, const char *line)
{
    int bad = 0;
    bool fast = strstr(line, "lyte.fast=1") != NULL;
    *s = (settings){ .name = "Lyte-OS", .buffer_ms = 20, .buffer_us = 20000, .fast = fast };
    while (*line) {
        size_t n = strcspn(line, " \t\r\n");
        char w[64];
        if (n && n < sizeof w) {
            memcpy(w, line, n);
            w[n] = 0;
            if (!strncmp(w, "lyte.name=", 10)) {
                const char *v = w + 10;
                size_t k = 0;
                while (isalnum((unsigned char)v[k]) || v[k] == '-') k++;
                if (k && !v[k] && k < sizeof s->name) memcpy(s->name, v, k + 1);
                else bad++;
            } else if (!strncmp(w, "lyte.buffer_ms=", 15)) {
                char *e;
                double v = strtod(w + 15, &e);   /* fast mode: 0.5 and up, else whole ones from 10 */
                if (isdigit((unsigned char)w[15]) && !*e && v >= (fast ? .5 : 10) && v <= 500 && (fast || !strchr(w + 15, '.'))) {
                    s->buffer_ms = (unsigned)v;
                    s->buffer_us = (unsigned)(v * 1000 + .5);
                }
                else bad++;
            } else if (!strncmp(w, "lyte.fast=", 10)) {
                if (strcmp(w + 10, "0") && strcmp(w + 10, "1")) bad++;
            } else if (!strncmp(w, "lyte.test=", 10)) {
                if (n - 10 < sizeof s->test) memcpy(s->test, w + 10, n - 9);
                else bad++;
            }
        } else if (n && !strncmp(line, "lyte.", 5)) bad++;
        line += n;
        line += strspn(line, " \t\r\n");
    }
    return bad;
}
#endif

/* Mods: changes to the game's scripts (.sb) written as text (scripts/<any>.txt), translated when the game starts. The language and what a
   mod can do with it: docs/MODS.md, "Scripts". GPL-3.0-or-later. */
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { MS_ERROR, MS_OK, MS_NO_FUNCTION };        /* MS_NO_FUNCTION: before / replace names a function this script does not have */

/* text (0-ended, not changed): the part of a script file below its [paths]; line: its first line's number. cur: the script it changes, or NULL
   for a new one. arm9: the game's program (n9 bytes from 0x02000000), which has the list of the functions scripts can call.
   *out: the new script (malloc). *parts: how many functions were changed or added. The reason of a failure is in err. */
int ms_apply(const uint8_t *cur, size_t n, const char *text, int line, const uint8_t *arm9, size_t n9, uint8_t **out, size_t *out_n, int *parts, char *err, size_t errn);

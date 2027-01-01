/* Changes to a file of the game without the file itself (data/<path>.diff): what sharing a mod packs in place of a changed game file. Only the
   new bytes are in it; the rest is said as "this part of the original", which every player has.
   "dDIF", u8 version 1, u8 length of the base's path, u16 0, u32 size and u32 FNV-1a of the base, u32 size and u32 FNV-1a of the new file, the base's
   path, then until the new file is full: u32 n + n bytes, or u32 (n | 0x80000000) + u32 place = n bytes of the base from there.
   GPL-3.0-or-later. */
#pragma once
#include <stdint.h>
#include <stddef.h>

#define DIFF_MAX 0x2000000
/* The changes from the base to the new file; *own = how many bytes of it are not in the base. NULL = out of memory or too big. To be freed. */
uint8_t *diff_make(const char *base, const uint8_t *old, size_t old_n, const uint8_t *now, size_t now_n, size_t *n, size_t *own);
int diff_base(const uint8_t *d, size_t n, char path[256]);         /* the path of the base; 0 = not such a file */
/* The new file, or NULL: not such a file, damaged, or made for another original (the other release). To be freed. */
uint8_t *diff_apply(const uint8_t *d, size_t n, const uint8_t *old, size_t old_n, size_t *now_n);

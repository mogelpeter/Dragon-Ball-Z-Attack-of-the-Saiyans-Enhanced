/* Mods: changes to the game's sprites (.chr) written as text (sprites/<any>.txt): colours, and own small pictures put on every frame. The mod holds
   nothing of the game; the sprite comes from the player's own copy. The format: docs/MODS.md, "Sprites as text". GPL-3.0-or-later. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* text (0-ended, not changed): what stands below the file's [path] line; line: the number of its first line. cur: the sprite it changes.
   Returns the new sprite (malloc, *out_n) or NULL with the reason in err. *parts: how many colours were set and pictures put. */
uint8_t *sp_apply(const uint8_t *cur, size_t n, const char *text, int line, size_t *out_n, int *parts, char *err, size_t errn);

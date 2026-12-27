/* Mods: changes to the game's battle database (bdat.bin) and script texts (.sb) from text files, worked out when the game starts.
   The same file formats as the dbzpack tool writes (docs/MODS.md). GPL-3.0-or-later. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define BDAT_MAX 0x20000u                   /* the game's buffer for bdat.bin */

/* One table file (<table>.tsv, text of length tn) onto cur (a bdat.bin of length n). orig[]: the ROM's own file, first in this language, then in
   the others: a cell equal to one of them was not changed by the mod and is left alone, so mods that change different cells go together.
   lang: the language of this file ("EN"). The text column of a text table is called like its language: a column of that name goes there, a column
   "text" into every language, "en" also into US and the other way round; a new row takes any language when its own is not given. only: the table
   file is meant for this language alone, whatever its text column is called.
   A number can also be a change of what is there ("*2", "/2", "+=5", "-=5"), and the row "*" means all rows.
   Returns the new file (malloc, *out_n) or NULL with the reason in err. *cells: how many cells were set. */
typedef struct { const uint8_t *d; size_t n; } Blob;
uint8_t *tab_apply(const uint8_t *cur, size_t n, const Blob *orig, int norig, const char *lang, int only, const char *table, const char *tsv, size_t tn, size_t *out_n, int *cells, char *err, size_t errn);

/* The changed strings of one script: num[i] gets the line text[i] (as dbzpack writes it: Windows-1252 tags and \xNN) */
uint8_t *sb_apply(const uint8_t *cur, size_t n, Blob orig, const int *num, char *const *text, int count, size_t *out_n, int *cells, char *err, size_t errn);

/* n letters of UTF-8 text as the game stores them (Windows-1252; \\ and \xNN): the length (dst needs n bytes) or -1 with the reason in err */
long mod_text(const char *src, size_t n, uint8_t *dst, char *err, size_t errn);

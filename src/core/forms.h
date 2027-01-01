/* Transformations of mods (forms/<any>.txt), see docs/MODS.md. GPL-3.0-or-later. */
#pragma once
#include <stddef.h>
/* Reads one file of forms (text, 0-ended; it is changed). Returns how many it holds, or -1 with the reason in err. use: 0 = only check it */
int forms_read(char *text, int use, char *err, size_t errn);
unsigned forms_hash(unsigned h);            /* FNV-1a over the forms in use, for the fingerprint of the mods */

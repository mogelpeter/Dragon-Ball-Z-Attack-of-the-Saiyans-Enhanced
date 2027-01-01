/* Transformations of mods (forms/<any>.txt), see docs/MODS.md. GPL-3.0-or-later. */
#pragma once
#include <stddef.h>
#include <stdint.h>
/* Reads one file of forms (text, 0-ended; it is changed). Returns how many it holds, or -1 with the reason in err. use: 0 = only check it */
int forms_read(char *text, int use, char *err, size_t errn);
void clothes_added(const char *path);       /* a new file of a mod: clothes, if it is btl/pc/bat_<name>NN.chr with NN from 10 on */
unsigned forms_hash(unsigned h);            /* FNV-1a over the forms in use, for the fingerprint of the mods */
/* The auras of the forms in use: ef/esp/pe001.esp and .evd once more with them in it (to be freed), made from the game's own files (pe001 and
   pe000.esp, as they are after the mods). 1 = done; 0 = these files do not fit, the forms have no aura then. */
int forms_want_auras(void);
int forms_auras(const uint8_t *esp, size_t nesp, const uint8_t *evd, size_t nevd, const uint8_t *states, size_t nstates, uint8_t **oesp, size_t *noesp, uint8_t **oevd, size_t *noevd);

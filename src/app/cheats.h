/* Built-in cheats (cheats_db.c, R4 / Action Replay format): parser, per-frame executor, enabled set in cheats.ini. GPL-3.0-or-later. */
#pragma once
#include <stdint.h>

typedef struct {
    char *name, *note;
    int depth;                  /* 0 = top level, 1 = inside a folder */
    int folder, one_only;       /* folder; only one code of it may be on */
    int parent;                 /* index of the folder, or -1 */
    int on, open;               /* code enabled / folder expanded */
    int hook, hook_shift;       /* experience (0) / AP (1) multiplier, message speed (2): runs through cheat_shift[] instead of patching code; -1 = none */
    int unsupported;            /* patches the game's program code or uses DS hardware: cannot work here (the program is recompiled, not interpreted) */
    int risky;                  /* the code's own note warns about it (e.g. "use at your own risk"): turning it on asks first and backs the save up */
    uint32_t *words; int nwords;
} Cheat;

#define CHEATS_MAX 19999
extern Cheat *g_cheats; extern int g_ncheats;
typedef struct { const char *id; uint32_t crc; const unsigned char *data; unsigned size; } CheatBlock;
extern const CheatBlock g_cheat_blocks[];   /* cheats_db.c, ends with id = 0 */
int cheats_load(const char *game, uint32_t hdr_crc, const char *ini_path);   /* number of codes found (0 = none for this game) */
void cheats_classify_all(void);
void cheats_save(void);       /* writes cheats.ini */
void cheats_toggle(int i);      /* flips a code (and saves cheats.ini) */
void cheats_apply(void);        /* once per frame: runs every enabled code against main RAM */
int cheats_active(void);
int cheats_writing(void);       /* codes that change game data are on (not only the message speed) */
const char *cheats_title(void);
int cheats_language_tick(int language);   /* keeps the game's language byte in step with the setting; returns the (maybe changed) language */

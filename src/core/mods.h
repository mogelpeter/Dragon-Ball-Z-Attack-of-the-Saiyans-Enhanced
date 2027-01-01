/* Mods: folders in <game>/mods that change or add files of the game (the ROM's file system), without touching the ROM.
   A mod is <game>/mods/<folder>/mod.ini plus any of: data/<path> (a file of the game as the installer extracts it, for example
   data/btl/res/win.imp, or a new one), tables/<table>.tsv (cells of the battle data), texts/<language>.txt (lines of the scripts),
   scripts/<any>.txt (functions of the scripts, translated at the start).
   The card reads see patched file tables and the mods' bytes; the ROM file is never written.
   GPL-3.0-or-later. */
#pragma once
#include <stdint.h>
#include <stdio.h>

#define MODS_MAX 64

typedef struct {
    char folder[96];            /* the folder name: the mod's id (settings.ini lists turned-off mods by it) */
    char name[96], version[32], author[64], game[32], needs[16], with[96];      /* with: a folder that is turned on together with it */
    char desc[400];
    int priority;               /* load order: lower first, a later mod wins a file both change; ties go by folder name */
    int enabled;                /* not in the turned-off list */
    int ok;                     /* fits this release and game version and has a valid mod.ini */
    char problem[200];          /* why it is not loaded (ok == 0), or what of it does not work */
    int nfiles;                 /* files it replaces */
    int nnew;                   /* new files: the game does not have them, but can open them now */
    int nedits, ncells;         /* files in tables/, texts/ and scripts/; cells, lines and functions they changed, over all languages */
    int lost;                   /* of its files in data/, how many a later mod has too */
    int loaded;                 /* applied at the start of this run */
} ModInfo;

extern ModInfo g_mods[MODS_MAX];
extern int g_nmods;

/* Reads <dir>/<folder>/mod.ini of every mod, sorted by load order. game_code: "BRPP" / "BRPE"; version: the game's version ("0.4.6");
   off: the turned-off folders, separated by ';'. Returns the number of mods found. */
int rt_mods_scan(const char *dir, const char *game_code, const char *version, const char *off);
/* Puts the files of every enabled, fitting mod over the ROM's files (call after rt_card_set_rom and after the cartridge header is in RAM, before
   the game starts; also without mods). Returns the number of files replaced and added; a message for the log goes to stderr. */
int rt_mods_apply(FILE *rom);
/* Card reads: the bytes at ROM address addr after the mods (patched file table, mod files placed past the ROM's end). */
void rt_mods_overlay(uint32_t addr, uint8_t *buf, uint32_t len);
const uint8_t *rt_mods_rom_tables(void);      /* the ROM header's 16 bytes at 0x40 (places of the file tables), when RAM holds the changed ones of mods with new files; else NULL */
void rt_mods_after_load(void);  /* a snapshot was loaded: the game in it goes on with the file tables of this run (it may come from a run with other new files) */
int rt_mods_active(void);       /* mods loaded in this run */
/* What of a mod's file data/<rel> can be shared. Nothing of the game goes out: of a changed game file only the changes (moddiff.h, *out, to be
   freed; the name gets ".diff" behind it). *own: how many bytes of the file are not the game's. */
enum { SHARE_NO, SHARE_WHOLE, SHARE_DIFF, SHARE_SAME };      /* not a file of this kind; new, as it is; *out; just like the game's (not needed) */
int rt_mods_share(const char *rel, const uint8_t *data, size_t size, uint8_t **out, size_t *n, size_t *own);
/* A text file of a mod (rel: "texts/EN.txt", "tables/skill.tsv", ...) without the lines and cells that are just like the game's. To be freed. */
char *rt_mods_share_text(const char *rel, const char *text, size_t n);
uint32_t rt_mods_fingerprint(void);   /* 0 without mods, else a hash of what the mods change (snapshots made with other mods are told apart) */

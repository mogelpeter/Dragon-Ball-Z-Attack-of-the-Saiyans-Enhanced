/* Mods: folders in <game>/mods whose files take the place of the game's own files (the ROM's file system), without touching the ROM.
   A mod is <game>/mods/<folder>/mod.ini plus data/<path>, where <path> is a file of the game as the installer extracts it
   (for example data/btl/res/win.imp). The card reads see a patched file table and the mod's bytes; the ROM file is never written.
   GPL-3.0-or-later. */
#pragma once
#include <stdint.h>
#include <stdio.h>

#define MODS_MAX 64

typedef struct {
    char folder[96];            /* the folder name: the mod's id (settings.ini lists turned-off mods by it) */
    char name[96], version[32], author[64], game[32], needs[16];
    char desc[400];
    int priority;               /* load order: lower first, a later mod wins a file both change; ties go by folder name */
    int enabled;                /* not in the turned-off list */
    int ok;                     /* fits this release and game version and has a valid mod.ini */
    char problem[200];          /* why it is not loaded (ok == 0) */
    int nfiles;                 /* files it replaces */
    int nnew;                   /* files it has that the game does not (ignored: only replacing files is supported) */
    int lost;                   /* of its files, how many a later mod replaces too */
    int loaded;                 /* applied at the start of this run */
} ModInfo;

extern ModInfo g_mods[MODS_MAX];
extern int g_nmods;

/* Reads <dir>/<folder>/mod.ini of every mod, sorted by load order. game_code: "BRPP" / "BRPE"; version: the game's version ("0.4.6");
   off: the turned-off folders, separated by ';'. Returns the number of mods found. */
int rt_mods_scan(const char *dir, const char *game_code, const char *version, const char *off);
/* Puts the files of every enabled, fitting mod over the ROM's files (call after rt_card_set_rom, before the game starts).
   Returns the number of files replaced; a message for the log goes to stderr. */
int rt_mods_apply(FILE *rom);
/* Card reads: the bytes at ROM address addr after the mods (patched file table, mod files placed past the ROM's end). */
void rt_mods_overlay(uint32_t addr, uint8_t *buf, uint32_t len);
int rt_mods_active(void);       /* mods loaded in this run */
uint32_t rt_mods_fingerprint(void);   /* 0 without mods, else a hash of what the mods change (snapshots made with other mods are told apart) */

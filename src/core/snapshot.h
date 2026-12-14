/* Snapshots (save states): the whole running game written to a file at a frame's end and loaded back later, like an emulator's save states.
   Every part of the machine writes and reads its state through one function per file (machine_snap, arm9_snap, ...): the same code
   does both directions, so what is saved is exactly what is loaded. The game's own save (the EEPROM's contents) is never part of a
   snapshot: loading one never changes dbz.sav, and the game saves into the save file as it is now. GPL-3.0-or-later. */
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef struct Snap { int loading; uint8_t *buf; size_t len, cap, pos; int err; } Snap;
void snap_bytes(Snap *s, void *p, size_t n);
#define SNAP(s, v) snap_bytes((s), &(v), sizeof(v))
/* a snapshot file is untrusted input: every loaded index / count is checked against its array; a failed check refuses the file and the
   game's state from before the load is put back (rt_snap_load) */
#define SNAP_OK(s, cond) do { if ((s)->loading && !(cond)) (s)->err = 1; } while (0)

/* one function per part of the machine (both directions) */
void machine_snap(Snap *s);     /* machine.c: RAM, IPC, timers, DMA, card, the save chip's bus state (not its contents) */
void arm9_snap(Snap *s);        /* arm9.c: ARM9 CPU, TCMs, palettes, VRAM, OAM, IO, CP15 */
void arm7_playtime_loaded(int64_t taken, int old_clock);   /* arm7.c: after a load, the game's play time goes on from the snapshot's */
void arm7_snap(Snap *s);        /* arm7.c: ARM7 CPU, IO, SPI, firmware, RTC */
void gx_snap(Snap *s);          /* gx.c: the 3D engine */
void gx_after_load(void);       /* gx.c: draws the hi-res 3D picture of the loaded state again */
void audio_snap(Snap *s);       /* audio.c: the mixer's channels */
void text_snap(Snap *s);        /* text.c: HD text: which letters are where */
struct CpuCtx; void cpu_snap(Snap *s, struct CpuCtx *x);   /* cpu.c */

#define SNAP_PREV_W 128         /* the preview: both screens at half size, the top one above the bottom one */
#define SNAP_PREV_H 192

typedef struct {
    char version[16];           /* the game's version that made it (to show; other versions can load it too) */
    int other_format;           /* 1 = its state is in another format than this build's: it cannot be loaded */
    char game[5];               /* BRPP / BRPE */
    int language;               /* the game's language in it */
    uint32_t mods;              /* rt_mods_fingerprint() when it was made (0 = no mods) */
    int64_t when;               /* unix time it was made */
    uint64_t frames;            /* frames the game had run since it was started (machine clock / 263) */
    uint32_t preview[SNAP_PREV_W * SNAP_PREV_H];   /* 0xFFRRGGBB */
} SnapInfo;

/* Writes a snapshot of the running game (call between two frames). top / bottom: the screens as shown (256 x 192 XRGB) for the preview,
   NULL for none. Returns NULL on success, otherwise a message. The file is written under a temporary name and then put in place. */
const char *rt_snap_write(const char *path, const char *version, const uint32_t *top, const uint32_t *bottom);
/* Reads a snapshot's header and preview (not its state). NULL on success. */
const char *rt_snap_info(const char *path, SnapInfo *info);
/* Loads a snapshot into the running game (call between two frames). version: this build's, for messages. Returns 0 = loaded, 1 = refused / failed (msg says why; the game
   was not changed), 2 = it was made with other mods than are loaded now (msg says so; call again with force_mods = 1 to load it anyway).
   The game's language becomes the snapshot's (rt_language). The save chip keeps its contents: the game reads it again whenever it saves or lists
   its files (it writes both copies of a file at every save), so saving after a load writes a valid, newest save. */
int rt_snap_load(const char *path, const char *version, int force_mods, char *msg, size_t msg_n);

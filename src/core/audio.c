/* ARM7 sound hardware: 16 channels (PCM8, PCM16, IMA-ADPCM, PSG square, noise) mixed to 32768 Hz stereo. The game's own ARM7 sound engine
   programs the registers (0x04000400..0x0400050F); we read them once per scanline. GPL-3.0-or-later. */
#include "machine.h"
#include "snapshot.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

uint8_t *rt_io7(void);
uint32_t a7_rd8(uint32_t a);

#define RATE 32768
#define BUF 16384                                              /* stereo frames kept before the front end drains them */
static int16_t out[BUF * 2]; static int nout;
static double acc;

typedef struct { int active; double phase; int64_t pos; int pred, idx, lpred, lidx; uint32_t lfsr; int16_t cur; int have; int offed; } Chan;
static Chan ch[16];
/* A write that switches a channel off or on (arm7.c). The mixer used to notice a new note only by looking at the
   register once per output sample: a channel that the game's sound driver stopped and started again at once (a new
   note on a channel that was still sounding) never restarted, it went on from the old position, which for a one-shot
   sample is past its end: the note was lost. Now the stop is taken at the write. */
void audio_key(int n, int on) {
    Chan *c = &ch[n & 15];
    if (!on) { if (c->active) c->offed = 1; c->active = 0; }
    else c->offed = 0;
}

static const int8_t idx_tab[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
static const uint16_t step_tab[89] = { 7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767 };

static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static int16_t rd16s(uint32_t a) { return (int16_t)(a7_rd8(a) | (a7_rd8(a + 1) << 8)); }

static void adpcm_step(Chan *c, int nib) {
    /* the DS computes the step in one go (GBATEK); adding step/8 + step/4 + step/2 + step rounds every part down and
       makes quiet (small-step) samples decode too small */
    int step = step_tab[c->idx], diff = ((nib & 7) * 2 + 1) * step / 8;
    c->pred += (nib & 8) ? -diff : diff; if (c->pred > 32767) c->pred = 32767; if (c->pred < -32767) c->pred = -32767;
    c->idx += idx_tab[nib & 7]; if (c->idx < 0) c->idx = 0; if (c->idx > 88) c->idx = 88;
}

/* advance a channel by one sample; returns 0 when a one-shot ends */
static int next_sample(int n, Chan *c, uint32_t cnt, uint32_t sad, uint32_t pnt, uint32_t len) {
    int fmt = (cnt >> 29) & 3, rep = (cnt >> 27) & 3;
    if (fmt == 3) {
        if (n >= 14) { int lsb = c->lfsr & 1; c->lfsr >>= 1; if (lsb) { c->lfsr ^= 0x6000; c->cur = -0x7FFF; } else c->cur = 0x7FFF; }
        else { int duty = 7 - ((cnt >> 24) & 7); c->cur = (c->pos & 7) > (int64_t)duty ? -0x7FFF : 0x7FFF; if (((cnt >> 24) & 7) == 7) c->cur = -0x7FFF; c->pos++; }
        return 1;
    }
    if (fmt == 2) {
        int64_t total = ((int64_t)pnt + len) * 8 - 8, loop = (int64_t)pnt * 8 - 8;
        if (c->pos == loop) { c->lpred = c->pred; c->lidx = c->idx; }
        if (c->pos >= total) { if (rep != 1) return 0; c->pos = loop; c->pred = c->lpred; c->idx = c->lidx; }
        uint8_t b = (uint8_t)a7_rd8(sad + 4 + (uint32_t)(c->pos >> 1));
        adpcm_step(c, (c->pos & 1) ? b >> 4 : b & 15); c->cur = (int16_t)c->pred; c->pos++; return 1;
    }
    int sh = fmt ? 1 : 0; int64_t total = ((int64_t)pnt + len) * 4 >> sh, loop = ((int64_t)pnt * 4) >> sh;
    if (c->pos >= total) { if (rep != 1) return 0; c->pos = loop; }
    c->cur = fmt ? rd16s(sad + (uint32_t)c->pos * 2) : (int16_t)((int8_t)a7_rd8(sad + (uint32_t)c->pos) * 256);
    c->pos++; return 1;
}

static void mix_one(void) {
    uint8_t *io = rt_io7(); uint32_t master = io[0x500] | (io[0x501] << 8);
    int64_t l = 0, r = 0;
    for (int n = 0; n < 16; n++) {
        uint8_t *R = io + 0x400 + n * 16; uint32_t cnt = rd32(R); Chan *c = &ch[n];
        c->offed = 0;
        if (!(cnt & 0x80000000u)) { c->active = 0; continue; }
        uint32_t sad = rd32(R + 4) & 0x07FFFFFF, tmr = R[8] | (R[9] << 8), pnt = R[10] | (R[11] << 8), len = rd32(R + 12) & 0x3FFFFF;
        int fmt = (cnt >> 29) & 3;
        if (!c->active) {                                       /* start */
            c->active = 1; c->phase = 0; c->pos = 0; c->have = 0; c->lfsr = 0x7FFF;
            if (fmt == 2) { c->pred = (int16_t)(a7_rd8(sad) | (a7_rd8(sad + 1) << 8)); c->idx = a7_rd8(sad + 2) & 127; if (c->idx > 88) c->idx = 88; c->lpred = c->pred; c->lidx = c->idx; }
        }
        if (n < 8 && fmt == 3) continue;
        if (n < 8 && fmt != 3 && len + pnt == 0) { R[3] &= 0x7F; c->active = 0; continue; }
        double step = (16756991.0 / (65536 - tmr ? 65536 - tmr : 1)) / RATE; if (fmt == 3 && n >= 8 && n < 14) step *= 1;
        if (!c->have) { if (!next_sample(n, c, cnt, sad, pnt, len)) { R[3] &= 0x7F; c->active = 0; continue; } c->have = 1; }
        c->phase += step;
        while (c->phase >= 1.0) { c->phase -= 1.0; if (!next_sample(n, c, cnt, sad, pnt, len)) { R[3] &= 0x7F; c->active = 0; break; } }
        if (!c->active) continue;
        static const int shift[4] = { 0, 1, 2, 4 };
        int vol = cnt & 127, pan = (cnt >> 16) & 127; int64_t s = ((int64_t)c->cur * vol / 128) >> shift[(cnt >> 8) & 3];
        l += s * (128 - pan) / 128; r += s * pan / 128;
    }
    if (!(master & 0x8000)) { l = r = 0; }
    else { int mv = master & 127; l = l * mv / 128; r = r * mv / 128; }
    if (l > 32767) l = 32767; if (l < -32768) l = -32768; if (r > 32767) r = 32767; if (r < -32768) r = -32768;
    if (nout < BUF) { out[nout * 2] = (int16_t)l; out[nout * 2 + 1] = (int16_t)r; nout++; }
}

static void dbg(void) {
    static int t; if (++t % 100000) return; uint8_t *io = rt_io7();
    fprintf(stderr, "[audio] master %04X ch0-15 cnt:", io[0x500] | (io[0x501] << 8)); for (int n = 0; n < 16; n++) fprintf(stderr, " %08X", rd32(io + 0x400 + n * 16)); fprintf(stderr, "\n");
}
static int dbg_on = -1;
void audio_tick(void) {
    if (dbg_on < 0) dbg_on = getenv("DBZ_AUDIODBG") != NULL;                                         /* once per scanline (63.56 us) */
    acc += (double)RATE * 355 * 6 / 33513982.0;
    while (acc >= 1.0) { acc -= 1.0; mix_one(); if (dbg_on) dbg(); }
}

/* snapshots: the channels' play positions and decoder state (a channel that ends clears its bit in the game's sound registers, so this is game state);
   mixed sound not yet handed to the sound card is dropped on a load */
void audio_snap(Snap *s) {
    SNAP(s, ch); SNAP(s, acc); if (s->loading) nout = 0;
    /* phase: below 1 on a running channel; a note that ended in the middle of a step keeps the rest, up to one step (511 at the
       highest pitch) */
    for (int i = 0; i < 16; i++) SNAP_OK(s, ch[i].idx >= 0 && ch[i].idx <= 88 && ch[i].lidx >= 0 && ch[i].lidx <= 88 && ch[i].phase >= 0 && ch[i].phase < 513);
    SNAP_OK(s, acc >= 0 && acc < 2);                             /* the mixer loops until both are below 1 */
}

int audio_drain(int16_t *dst, int max_frames) {                 /* hands over the mixed stereo frames; returns the count */
    int n = nout < max_frames ? nout : max_frames; memcpy(dst, out, (size_t)n * 4);
    memmove(out, out + n * 2, (size_t)(nout - n) * 4); nout -= n; return n;
}

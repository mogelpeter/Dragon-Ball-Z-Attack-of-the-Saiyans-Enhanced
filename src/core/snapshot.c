/* Snapshots (snapshot.h): the file, its checks and the order in which the parts of the machine write / read their state. GPL-3.0-or-later.

   File: "DBZSNAP\x1A", a fixed header (format, game version, release, cartridge header CRC, language, mods, time, frames, sizes, CRC of the
   state), the preview (128 x 192 RGB), then the state, LZ4-style compressed. The state is a list of parts, each "tag, length, bytes".
   Which versions of the game can load it: every one with the same SNAP_FORMAT (the version in the header is only shown to the player). As a
   second check every part must have exactly the length this build writes. A snapshot that fails either is refused before anything is
   changed, never loaded half or wrong. The header and the preview never change, so the list can show snapshots of any format. */
#include "snapshot.h"
#include "machine.h"
#include "mods.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
__declspec(dllimport) int __stdcall MoveFileExA(const char *from, const char *to, unsigned long flags);
#endif

/* RULE: goes up by one whenever a *_snap function writes something else than before: a value added, removed, moved or resized, or one that keeps
   its size but means something else (the length check cannot see that). Not for changes that leave the state alone (drawing, window, sound
   output): then the players' snapshots from older versions keep loading. 1 = since 0.6.0. */
#define SNAP_FORMAT 1
#define HDR_SIZE 80
#define HDR_CLOCK 27         /* the last byte of the version field: 1 = made with a clock that answers the time-only read */

/* ---- the serializer: one function per part, the same code saves and loads ---- */
void snap_bytes(Snap *s, void *p, size_t n) {
    if (s->err) return;
    if (s->loading) {
        if (s->pos + n > s->len) { s->err = 1; return; }
        memcpy(p, s->buf + s->pos, n); s->pos += n; return;
    }
    if (s->len + n > s->cap) {
        size_t c = s->cap ? s->cap : 1 << 20; while (c < s->len + n) c *= 2;
        uint8_t *b = realloc(s->buf, c); if (!b) { s->err = 1; return; }
        s->buf = b; s->cap = c;
    }
    memcpy(s->buf + s->len, p, n); s->len += n;
}

static const struct { const char *tag; void (*fn)(Snap *); } parts[] = {
    { "MACH", machine_snap }, { "ARM9", arm9_snap }, { "ARM7", arm7_snap }, { "GX3D", gx_snap }, { "AUDI", audio_snap }, { "TEXT", text_snap },
};
#define NPARTS (int)(sizeof parts / sizeof parts[0])

static void run_parts(Snap *s) {
    for (int i = 0; i < NPARTS && !s->err; i++) {
        uint32_t tag, len = 0; memcpy(&tag, parts[i].tag, 4);
        if (!s->loading) {
            snap_bytes(s, &tag, 4); size_t at = s->len; snap_bytes(s, &len, 4);
            parts[i].fn(s);
            if (!s->err) { len = (uint32_t)(s->len - at - 4); memcpy(s->buf + at, &len, 4); }
        } else {
            uint32_t t; snap_bytes(s, &t, 4); snap_bytes(s, &len, 4);
            if (s->err || t != tag) { s->err = 1; return; }
            size_t start = s->pos; parts[i].fn(s);
            if (s->pos - start != len) s->err = 1;
        }
    }
}
/* the parts' tags and lengths in a state: equal to this build's = the same layout */
static int same_layout(const uint8_t *a, size_t an, const uint8_t *b, size_t bn) {
    if (an != bn) return 0;
    size_t p = 0;
    for (int i = 0; i < NPARTS; i++) {
        if (p + 8 > an || memcmp(a + p, b + p, 8)) return 0;
        uint32_t len; memcpy(&len, a + p + 4, 4); p += 8 + len;
    }
    return p == an;
}

/* ---- CRC-32 and an LZ4-style compressor (literal runs and matches up to 64 KiB back) ---- */
static uint32_t crc_tab[256];
static uint32_t crc32b(const uint8_t *p, size_t n) {
    if (!crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1)); crc_tab[i] = c; }
    uint32_t c = 0xFFFFFFFF; for (size_t i = 0; i < n; i++) c = crc_tab[(c ^ p[i]) & 255] ^ (c >> 8); return ~c;
}
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static size_t put_len(uint8_t *o, size_t n) { size_t k = 0; while (n >= 255) { o[k++] = 255; n -= 255; } o[k++] = (uint8_t)n; return k; }
static size_t lz_pack(const uint8_t *in, size_t n, uint8_t *out) {          /* out: at least n + n / 255 + 16 bytes */
    static uint32_t ht[1 << 16]; memset(ht, 0, sizeof ht);
    size_t ip = 0, anchor = 0, op = 0;
    while (n >= 12 && ip + 12 <= n) {
        uint32_t seq = rd32(in + ip), h = (seq * 2654435761u) >> 16; size_t ref = ht[h]; ht[h] = (uint32_t)ip + 1;
        if (!ref || ip - (ref - 1) > 65535 || rd32(in + ref - 1) != seq) { ip++; continue; }
        ref--; size_t ml = 4; while (ip + ml < n && in[ref + ml] == in[ip + ml]) ml++;
        size_t lit = ip - anchor; uint8_t *tok = out + op++;
        *tok = (uint8_t)((lit >= 15 ? 15 : lit) << 4 | (ml - 4 >= 15 ? 15 : ml - 4));
        if (lit >= 15) op += put_len(out + op, lit - 15);
        memcpy(out + op, in + anchor, lit); op += lit;
        size_t off = ip - ref; out[op++] = (uint8_t)off; out[op++] = (uint8_t)(off >> 8);
        if (ml - 4 >= 15) op += put_len(out + op, ml - 4 - 15);
        ip += ml; anchor = ip;
    }
    size_t lit = n - anchor; out[op++] = (uint8_t)((lit >= 15 ? 15 : lit) << 4);
    if (lit >= 15) op += put_len(out + op, lit - 15);
    memcpy(out + op, in + anchor, lit); op += lit;
    return op;
}
static int lz_unpack(const uint8_t *in, size_t n, uint8_t *out, size_t outn) {   /* 1 = exactly outn bytes came out */
    size_t ip = 0, op = 0;
    while (ip < n) {
        uint8_t tok = in[ip++]; size_t lit = tok >> 4, ml = tok & 15;
        if (lit == 15) { uint8_t b; do { if (ip >= n) return 0; b = in[ip++]; lit += b; } while (b == 255); }
        if (ip + lit > n || op + lit > outn) return 0;
        memcpy(out + op, in + ip, lit); ip += lit; op += lit;
        if (ip >= n) break;                                                  /* the last run has no match */
        if (ip + 2 > n) return 0;
        size_t off = in[ip] | (size_t)in[ip + 1] << 8; ip += 2;
        if (ml == 15) { uint8_t b; do { if (ip >= n) return 0; b = in[ip++]; ml += b; } while (b == 255); }
        ml += 4;
        if (!off || off > op || op + ml > outn) return 0;
        for (size_t k = 0; k < ml; k++, op++) out[op] = out[op - off];
    }
    return op == outn;
}

/* ---- header ---- */
static uint32_t cart_crc(void) {                                             /* the header as in the ROM: mods with new files change its places of the file tables */
    uint8_t h[0x15E]; memcpy(h, ram + 0x3FFE00, sizeof h); const uint8_t *t = rt_mods_rom_tables(); if (t) memcpy(h + 0x40, t, 16);
    return crc32b(h, sizeof h);
}
static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void put64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }
static uint64_t get64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

static int write_file(const char *path, const uint8_t *a, size_t an, const uint8_t *b, size_t bn, const uint8_t *c, size_t cn) {
    char tmp[1100]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb"); if (!f) return 0;
    int ok = fwrite(a, 1, an, f) == an && fwrite(b, 1, bn, f) == bn && fwrite(c, 1, cn, f) == cn && fflush(f) == 0; ok &= fclose(f) == 0;
    if (!ok) { remove(tmp); return 0; }
#ifdef _WIN32
    if (!MoveFileExA(tmp, path, 1 | 8)) { remove(tmp); return 0; }
#else
    if (rename(tmp, path)) { remove(tmp); return 0; }
#endif
    return 1;
}

static void make_preview(uint8_t *rgb, const uint32_t *top, const uint32_t *bottom) {   /* both screens, each at half size (2 x 2 pixels averaged) */
    for (int y = 0; y < SNAP_PREV_H; y++) for (int x = 0; x < SNAP_PREV_W; x++) {
        const uint32_t *src = y < 96 ? top : bottom; int sy = (y % 96) * 2, sx = x * 2; uint32_t r = 0, g = 0, b = 0;
        if (src) for (int k = 0; k < 4; k++) { uint32_t p = src[(sy + (k >> 1)) * 256 + sx + (k & 1)]; r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255; }
        uint8_t *o = rgb + (y * SNAP_PREV_W + x) * 3; o[0] = (uint8_t)(r / 4); o[1] = (uint8_t)(g / 4); o[2] = (uint8_t)(b / 4);
    }
}

const char *rt_snap_write(const char *path, const char *version, const uint32_t *top, const uint32_t *bottom) {
    Snap s = { 0 }; run_parts(&s);
    if (s.err) { free(s.buf); return "Out of memory."; }
    size_t cap = s.len + s.len / 255 + 64; uint8_t *z = malloc(cap); if (!z) { free(s.buf); return "Out of memory."; }
    size_t zn = lz_pack(s.buf, s.len, z);
    uint8_t h[HDR_SIZE] = { 0 }; static uint8_t prev[SNAP_PREV_W * SNAP_PREV_H * 3];
    memcpy(h, "DBZSNAP\x1A", 8); put32(h + 8, SNAP_FORMAT); snprintf((char *)h + 12, 16, "%s", version ? version : "");
    h[HDR_CLOCK] = 1;                                                        /* (0 in snapshots up to 0.6.3, whose version text ends before it) */
    memcpy(h + 28, ram + 0x3FFE00 + 0xC, 4); put32(h + 32, cart_crc()); put32(h + 36, (uint32_t)rt_language); put32(h + 40, rt_mods_fingerprint());
    put64(h + 44, (uint64_t)(int64_t)time(NULL)); put64(h + 52, machine_clock / 263);
    put32(h + 60, (uint32_t)s.len); put32(h + 64, (uint32_t)zn); put32(h + 68, crc32b(s.buf, s.len)); put32(h + 72, SNAP_PREV_W); put32(h + 76, SNAP_PREV_H);
    make_preview(prev, top, bottom);
    int ok = write_file(path, h, sizeof h, prev, sizeof prev, z, zn);
    free(z); free(s.buf);
    return ok ? NULL : "The snapshot file could not be written (disk full or the folder is read-only?).";
}

static const char *read_head(FILE *f, uint8_t *h) {
    if (fread(h, 1, HDR_SIZE, f) != HDR_SIZE || memcmp(h, "DBZSNAP\x1A", 8)) return "This is not a snapshot of this game.";
    if (rd32(h + 72) != SNAP_PREV_W || rd32(h + 76) != SNAP_PREV_H) return "This is not a snapshot of this game.";
    return NULL;
}
const char *rt_snap_info(const char *path, SnapInfo *in) {
    FILE *f = fopen(path, "rb"); if (!f) return "The snapshot cannot be opened.";
    uint8_t h[HDR_SIZE]; const char *e = read_head(f, h);
    if (!e) {
        static uint8_t prev[SNAP_PREV_W * SNAP_PREV_H * 3];
        memset(in, 0, sizeof *in); memcpy(in->version, h + 12, 15); in->other_format = rd32(h + 8) != SNAP_FORMAT; memcpy(in->game, h + 28, 4);
        in->language = (int)rd32(h + 36); in->mods = rd32(h + 40); in->when = (int64_t)get64(h + 44); in->frames = get64(h + 52);
        if (fread(prev, 1, sizeof prev, f) == sizeof prev) for (int i = 0; i < SNAP_PREV_W * SNAP_PREV_H; i++) in->preview[i] = 0xFF000000u | prev[i * 3] << 16 | prev[i * 3 + 1] << 8 | prev[i * 3 + 2];
    }
    fclose(f); return e;
}

int rt_snap_load(const char *path, const char *version, int force_mods, char *msg, size_t msg_n) {
#define FAIL(...) do { snprintf(msg, msg_n, __VA_ARGS__); free(z); free(raw); free(cur.buf); if (f) fclose(f); return 1; } while (0)
    uint8_t *z = NULL, *raw = NULL; Snap cur = { 0 }; uint8_t h[HDR_SIZE];
    FILE *f = fopen(path, "rb"); if (!f) FAIL("The snapshot cannot be opened.");
    const char *e = read_head(f, h); if (e) FAIL("%s", e);
    char ver[16] = { 0 }; memcpy(ver, h + 12, 15);
    if (rd32(h + 8) != SNAP_FORMAT) FAIL("This snapshot was made by version %s of the game, which keeps snapshots in another format than this version (%s). It cannot be loaded here (your game's own save is not affected).", ver[0] ? ver : "?", version ? version : "?");
    if (memcmp(h + 28, ram + 0x3FFE00 + 0xC, 4) || rd32(h + 32) != cart_crc()) FAIL("This snapshot was made with another release of the game (%.4s).", (const char *)h + 28);
    if (rd32(h + 40) != rt_mods_fingerprint() && !force_mods) {
        snprintf(msg, msg_n, "%s", rd32(h + 40) ? (rt_mods_fingerprint() ? "This snapshot was made with other mods than the ones loaded now." : "This snapshot was made with mods that are not loaded now.")
                                             : "This snapshot was made without the mods that are loaded now.");
        fclose(f); return 2;
    }
    if (rd32(h + 36) < 1 || rd32(h + 36) > 5) FAIL("This snapshot holds values this game never makes (it was changed or not made by this game). It was not loaded.");     /* the language */
    uint32_t rawn = rd32(h + 60), zn = rd32(h + 64);
    if (fseek(f, HDR_SIZE + SNAP_PREV_W * SNAP_PREV_H * 3, SEEK_SET)) FAIL("The snapshot file is cut off.");
    z = malloc(zn ? zn : 1); raw = malloc(rawn ? rawn : 1); if (!z || !raw) FAIL("Out of memory.");
    if (fread(z, 1, zn, f) != zn) FAIL("The snapshot file is cut off.");
    fclose(f); f = NULL;
    if (!lz_unpack(z, zn, raw, rawn) || crc32b(raw, rawn) != rd32(h + 68)) FAIL("The snapshot file is damaged (its check sum does not match). It was not loaded.");
    run_parts(&cur);                                                         /* this build's layout, to compare with */
    if (cur.err) FAIL("Out of memory.");
    if (!same_layout(raw, rawn, cur.buf, cur.len)) FAIL("This snapshot was made by another build of the game (version %s) and cannot be loaded.", ver[0] ? ver : "?");
    Snap s = { 1, raw, rawn, rawn, 0, 0 }; run_parts(&s);                    /* every part has the length it reads; its values are checked while loading */
    if (s.err) {                                                             /* an index out of range: not made by this game. Put the state from before back */
        Snap back = { 1, cur.buf, cur.len, cur.len, 0, 0 }; run_parts(&back);
        FAIL("This snapshot holds values this game never makes (it was changed or not made by this game). It was not loaded.");
    }
    rt_language = (int)rd32(h + 36);
    gx_after_load(); rt_mods_after_load();
    arm7_playtime_loaded((int64_t)get64(h + 44), !h[HDR_CLOCK]);
    free(z); free(raw); free(cur.buf);
    msg[0] = 0; return 0;
#undef FAIL
}

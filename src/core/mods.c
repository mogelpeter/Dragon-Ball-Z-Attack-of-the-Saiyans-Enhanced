/* Mods: files from <game>/mods/<folder>/ in the game's ROM file system, at the card level. The ROM is never written.
   The NDS file system has a name table (FNT: folders and names -> file ids) and an allocation table (FAT: per file id the start and end
   address on the card). A replaced file gets a new place past the end of the ROM file and its FAT entry is changed. The game opens its files by
   path, so new files work too: both tables are built again with them at a place of their own (TAB_FAT, TAB_FNT) and the cartridge header in RAM
   names that place. Card reads of the tables and of the mods' files are answered from memory: the game sees an ordinary card.
   Tables (tables/), texts (texts/), script changes (scripts/) and sprite changes (sprites/) of all mods are worked into the game's own files one
   after the other (modtables.c, modscript.c, modsprite.c). GPL-3.0-or-later. */
#include "mods.h"
#include "modtables.h"
#include "modscript.h"
#include "modsprite.h"
#include "moddiff.h"
#include "forms.h"
#include "machine.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>
#define _strnicmp strncasecmp
#define _stricmp strcasecmp
#endif

ModInfo g_mods[MODS_MAX];
int g_nmods;
static char mods_dir[700];

/* ---- the ROM's file system ---- */
/* The rebuilt tables are always at these addresses, also in a run without new files (then they are a copy of the ROM's): a snapshot made with
   new files and loaded without them still finds its tables. */
#define TAB_FAT 0x30000000u
#define TAB_FNT 0x30400000u
static FILE *rom_f;
static uint32_t fat_off, fat_size, nfiles_rom;
static uint8_t rom_tab[16];              /* the ROM header's four words about the tables */
static uint8_t *fat, *fnt; static uint32_t fnt_size;      /* patched copy of the FAT; the ROM's FNT */
static uint8_t *fat2, *fnt2; static uint32_t fat2_size, fnt2_size;      /* with the mods' new files (else the two above) */
static char **fpath;                     /* file id -> "btl/res/win.imp" */
static uint32_t *by_name, nby_name;      /* file ids sorted by path */
typedef struct { uint32_t addr, size; uint8_t *data; int owner; } Repl;
static Repl *repl; static int nrepl;     /* one per replaced file id (index = position, file id in repl_id); after the ROM's ids come the new files */
static uint32_t *repl_id; static int *repl_at;                        /* file id -> position in repl + 1 */
typedef struct { char *path; Repl r; uint32_t id; } NewFile;
static NewFile *newf; static int nnewf;
static Repl *sorted; static int nsorted; /* everything placed past the ROM, by address (card reads) */
static int active;

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static void wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void wr16(uint8_t *p, uint32_t v) { uint16_t h = (uint16_t)v; memcpy(p, &h, 2); }

static void fnt_walk(unsigned dir, const char *prefix, int depth) {
    if (depth > 32 || (dir & 0xFFF) * 8 + 8 > fnt_size) return;
    const uint8_t *e = fnt + (dir & 0xFFF) * 8; uint32_t off = rd32(e); unsigned id = rd16(e + 4);
    while (off < fnt_size) {
        unsigned b = fnt[off++]; if (!b) break;
        unsigned len = b & 0x7F; if (off + len > fnt_size) break;
        char path[512]; snprintf(path, sizeof path, "%s%.*s", prefix, (int)len, (const char *)fnt + off); off += len;
        if (b & 0x80) { if (off + 2 > fnt_size) break; unsigned sub = rd16(fnt + off); off += 2; strncat(path, "/", sizeof path - strlen(path) - 1); fnt_walk(sub, path, depth + 1); }
        else { if (id < nfiles_rom && !fpath[id]) { fpath[id] = malloc(strlen(path) + 1); if (fpath[id]) strcpy(fpath[id], path); } id++; }
    }
}
static int by_name_cmp(const void *a, const void *b) { return _stricmp(fpath[*(const uint32_t *)a], fpath[*(const uint32_t *)b]); }

static int fs_read(void) {
    if (fat) return 1;
    if (!rom_f) return 0;
    uint8_t h[0x50]; fseek(rom_f, 0, SEEK_SET); if (fread(h, 1, sizeof h, rom_f) != sizeof h) return 0;
    memcpy(rom_tab, h + 0x40, 16);
    uint32_t fnt_off = rd32(h + 0x40); fnt_size = rd32(h + 0x44); fat_off = rd32(h + 0x48); fat_size = rd32(h + 0x4C);
    if (fnt_size < 8 || !fat_size || fnt_size > 0x400000 || fat_size > 0x78000) return 0;      /* file ids end at 0xF000 */
    fnt = malloc(fnt_size); fat = malloc(fat_size);
    if (fnt && fat) {
        fseek(rom_f, (long)fnt_off, SEEK_SET); int ok = fread(fnt, 1, fnt_size, rom_f) == fnt_size;
        fseek(rom_f, (long)fat_off, SEEK_SET); ok &= fread(fat, 1, fat_size, rom_f) == fat_size;
        nfiles_rom = fat_size / 8; fpath = calloc(nfiles_rom, sizeof *fpath); by_name = malloc(nfiles_rom * sizeof *by_name); repl_at = calloc(nfiles_rom, sizeof *repl_at);
        if (ok && fpath && by_name && repl_at) {
            fnt_walk(0xF000, "", 0); nby_name = 0;
            for (uint32_t i = 0; i < nfiles_rom; i++) if (fpath[i]) by_name[nby_name++] = i;
            qsort(by_name, nby_name, sizeof *by_name, by_name_cmp);
            fat2 = fat; fat2_size = fat_size; fnt2 = fnt; fnt2_size = fnt_size; return 1;
        }
    }
    free(fnt); free(fat); fnt = fat = NULL; return 0;
}
static int fs_lookup(const char *path) {                             /* Windows folders do not keep the case reliably: it is ignored, as the game does */
    uint32_t a = 0, b = nby_name;
    while (a < b) { uint32_t m = (a + b) / 2; int c = _stricmp(path, fpath[by_name[m]]); if (!c) return (int)by_name[m]; if (c < 0) b = m; else a = m + 1; }
    return -1;
}

/* ---- mod.ini ---- */
static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s); while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}
static void ver_parse(const char *s, int v[3]) { v[0] = v[1] = v[2] = 0; for (int i = 0; i < 3 && *s; i++) { v[i] = atoi(s); while (*s && *s != '.') s++; if (*s) s++; } }
static int ver_cmp(const char *a, const char *b) { int x[3], y[3]; ver_parse(a, x); ver_parse(b, y); for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1; return 0; }
static int in_list(const char *list, const char *word) {           /* word in a ';' / ',' separated list (case ignored) */
    size_t n = strlen(word);
    for (const char *p = list; *p; ) {
        while (*p == ';' || *p == ',' || *p == ' ') p++;
        const char *q = p; while (*q && *q != ';' && *q != ',') q++;
        const char *e = q; while (e > p && e[-1] == ' ') e--;
        if ((size_t)(e - p) == n && !_strnicmp(p, word, n)) return 1;
        p = q;
    }
    return 0;
}

static void read_ini(ModInfo *m, const char *path, const char *game_code, const char *version) {
    snprintf(m->name, sizeof m->name, "%s", m->folder); m->ok = 1;
    FILE *f = fopen(path, "r");
    if (!f) { m->ok = 0; snprintf(m->problem, sizeof m->problem, "It has no mod.ini."); return; }
    char line[600];
    while (fgets(line, sizeof line, f)) {
        char *t = trim(line); if (!*t || *t == '#' || *t == ';' || *t == '[') continue;
        char *eq = strchr(t, '='); if (!eq) continue;
        *eq = 0; char *k = trim(t), *v = trim(eq + 1);
        if (!_stricmp(k, "with") || !_stricmp(k, "game") || !_stricmp(k, "needs")) for (char *c = v; *c; c++) if (*c == '#' && (c == v || c[-1] == ' ' || c[-1] == '\t')) { *c = 0; v = trim(v); break; }      /* a remark behind it */
        if (!_stricmp(k, "name")) snprintf(m->name, sizeof m->name, "%s", v);
        else if (!_stricmp(k, "version")) snprintf(m->version, sizeof m->version, "%s", v);
        else if (!_stricmp(k, "author")) snprintf(m->author, sizeof m->author, "%s", v);
        else if (!_stricmp(k, "game")) snprintf(m->game, sizeof m->game, "%s", v);
        else if (!_stricmp(k, "needs")) snprintf(m->needs, sizeof m->needs, "%s", v);
        else if (!_stricmp(k, "with")) snprintf(m->with, sizeof m->with, "%s", v);
        else if (!_stricmp(k, "priority")) m->priority = atoi(v);
        else if (!_stricmp(k, "description")) { size_t n = strlen(m->desc); snprintf(m->desc + n, sizeof m->desc - n, "%s%s", n ? " " : "", v); }
    }
    fclose(f);
    if (m->game[0] && !in_list(m->game, "any")) {                   /* BRPP / EU / Europe, BRPE / USA / US */
        int eu = !strcmp(game_code, "BRPP");
        int fits = in_list(m->game, game_code) || (eu ? in_list(m->game, "EU") || in_list(m->game, "Europe") : in_list(m->game, "USA") || in_list(m->game, "US"));
        if (!fits) { m->ok = 0; snprintf(m->problem, sizeof m->problem, "It is made for the %s release, this game is the %s release.", m->game, eu ? "European (BRPP)" : "USA (BRPE)"); }
    }
    if (m->ok && m->needs[0] && version && ver_cmp(version, m->needs) < 0) { m->ok = 0; snprintf(m->problem, sizeof m->problem, "It needs version %s of this game or newer (this is %s). Update the game first.", m->needs, version); }
}

static int mod_order(const void *a, const void *b) {
    const ModInfo *x = a, *y = b;
    if (x->priority != y->priority) return x->priority < y->priority ? -1 : 1;
    return _stricmp(x->folder, y->folder);
}

/* ---- folders ---- */
typedef void (*walk_fn)(const char *full, const char *rel, void *ud);
static void walk(const char *dir, const char *rel, int depth, int files, walk_fn fn, void *ud) {
    if (depth > 16) return;
#ifdef _WIN32
    char pat[1024]; snprintf(pat, sizeof pat, "%s/*", dir);
    WIN32_FIND_DATAA d; HANDLE h = FindFirstFileA(pat, &d); if (h == INVALID_HANDLE_VALUE) return;
    do {
        const char *n = d.cFileName; if (n[0] == '.') continue;
        int isdir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    DIR *dd = opendir(dir); if (!dd) return; struct dirent *de;
    while ((de = readdir(dd))) {
        const char *n = de->d_name; if (n[0] == '.') continue;
        char fp[1024]; snprintf(fp, sizeof fp, "%s/%s", dir, n); struct stat st; if (stat(fp, &st)) continue; int isdir = S_ISDIR(st.st_mode);
#endif
        char full[1024], r[600]; snprintf(full, sizeof full, "%s/%s", dir, n); snprintf(r, sizeof r, "%s%s%s", rel, *rel ? "/" : "", n);
        if (!files) { if (isdir) fn(full, r, ud); }
        else if (isdir) walk(full, r, depth + 1, files, fn, ud);
        else fn(full, r, ud);
#ifdef _WIN32
    } while (FindNextFileA(h, &d));
    FindClose(h);
#else
    }
    closedir(dd);
#endif
}

static const char *scan_code, *scan_ver, *scan_off;
static void scan_one(const char *full, const char *rel, void *ud) {
    (void)ud; if (g_nmods >= MODS_MAX) return;
    ModInfo *m = &g_mods[g_nmods++]; memset(m, 0, sizeof *m);
    snprintf(m->folder, sizeof m->folder, "%s", rel);
    char ini[1100]; snprintf(ini, sizeof ini, "%s/mod.ini", full);
    read_ini(m, ini, scan_code, scan_ver);
    m->enabled = !in_list(scan_off, m->folder);
}
int rt_mods_scan(const char *dir, const char *game_code, const char *version, const char *off) {
    g_nmods = 0; snprintf(mods_dir, sizeof mods_dir, "%s", dir);
    scan_code = game_code; scan_ver = version; scan_off = off ? off : "";
    walk(dir, "", 0, 0, scan_one, NULL);
    qsort(g_mods, g_nmods, sizeof *g_mods, mod_order);
    return g_nmods;
}

/* ---- applying ---- */
static uint32_t next_addr; static size_t total_bytes;
static int cur_mod, cur_load;
static void problem(ModInfo *m, const char *what, const char *arg) { if (!m->problem[0]) snprintf(m->problem, sizeof m->problem, "%s%s", what, arg); }

static uint8_t *read_whole(const char *full, size_t max, size_t *n) {      /* + a 0 behind it */
    FILE *f = fopen(full, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = sz < 0 || (size_t)sz > max ? NULL : malloc((size_t)sz + 1);
    if (d && fread(d, 1, (size_t)sz, f) != (size_t)sz) { free(d); d = NULL; }
    fclose(f); if (d) { d[sz] = 0; *n = (size_t)sz; } return d;
}
static void place(Repl *r, uint8_t *data, size_t sz, int owner) {          /* takes data */
    if (r->data) { total_bytes -= r->size; free(r->data); }
    r->data = data; r->size = (uint32_t)sz; r->owner = owner; r->addr = next_addr;
    next_addr = (next_addr + (uint32_t)sz + 0x1FF) & ~0x1FFu; total_bytes += sz;
}
static int replace_file(uint32_t id, uint8_t *data, size_t sz, int owner) {      /* takes data */
    if (!repl_at[id]) {
        Repl *nr = realloc(repl, (nrepl + 1) * sizeof *repl); if (nr) repl = nr;
        uint32_t *ni = realloc(repl_id, (nrepl + 1) * sizeof *repl_id); if (ni) repl_id = ni;
        if (!nr || !ni) { free(data); return 0; }
        memset(&repl[nrepl], 0, sizeof *repl); repl_id[nrepl++] = id; repl_at[id] = nrepl;
    }
    Repl *r = &repl[repl_at[id] - 1]; place(r, data, sz, owner);
    wr32(fat + id * 8, r->addr); wr32(fat + id * 8 + 4, r->addr + r->size); return 1;
}
static uint8_t *rom_file(uint32_t id, size_t *n) {                         /* a file as it is in the ROM (its place: read before anything is patched) */
    static uint8_t *fat0; if (!fat0) { if (!(fat0 = malloc(fat_size))) return NULL; fseek(rom_f, (long)rd32(rom_tab + 8), SEEK_SET); if (fread(fat0, 1, fat_size, rom_f) != fat_size) { free(fat0); fat0 = NULL; return NULL; } }
    uint32_t a = rd32(fat0 + id * 8), e = rd32(fat0 + id * 8 + 4); if (e < a || e - a > 0x2000000) return NULL;
    uint8_t *d = malloc(e - a + 1); if (!d) return NULL;
    fseek(rom_f, (long)a, SEEK_SET); if (fread(d, 1, e - a, rom_f) != e - a) { free(d); return NULL; }
    *n = e - a; return d;
}
static const uint8_t *file_now(uint32_t id, size_t *n, uint8_t **tmp) {    /* a file after the mods so far; *tmp is to be freed */
    *tmp = NULL; if (repl_at[id]) { *n = repl[repl_at[id] - 1].size; return repl[repl_at[id] - 1].data; }
    return *tmp = rom_file(id, n);
}

/* The effects of the enemies (ef/esd/peNNN_NNN.esd / .evd) are not files of their own: they lie in one archive, etc/pe.zea. A mod's file of
   such a name takes its place in there. Archive: u32, u32 count, 8 bytes, then per effect u32 number (first number << 12 | second), u16 place
   (in 0x100 bytes) and size of the .esd, the same of the packed .evd, u32 unpacked size of the .evd. */
static int effect_file(const char *rel, uint8_t *data, size_t sz) {        /* 1 = done (data taken), 0 = not such a file, -1 = refused (data taken) */
    unsigned a, b; char k, low[24]; int e = 0; if (strlen(rel) != 20) return 0;
    for (int i = 0; i < 21; i++) low[i] = (char)tolower((unsigned char)rel[i]);
    if (strncmp(low, "ef/esd/pe", 9) || sscanf(low + 9, "%3u_%3u.e%cd%n", &a, &b, &k, &e) != 3 || e != 11) return 0;
    int id = fs_lookup("etc/pe.zea"); if ((k != 's' && k != 'v') || id < 0) return 0;
    size_t n; uint8_t *tmp; const uint8_t *z = file_now((uint32_t)id, &n, &tmp); int r = 0;
    if (z && n >= 16 && rd32(z + 4) <= (n - 16) / 16) for (uint32_t i = 0; i < rd32(z + 4); i++) {
        if (rd32(z + 16 + 16 * i) != (a << 12 | b)) continue;
        size_t at = (n + 0xFF) & ~(size_t)0xFF; r = -1;
        if (sz > 0xFFFF || sz < 4 || at >> 8 > 0xFFFF) break;               /* the archive has 16 bits for a size and a place */
        uint8_t *nz = calloc(1, at + sz); if (!nz) break;
        memcpy(nz, z, n); memcpy(nz + at, data, sz); uint8_t *ent = nz + 16 + 16 * i + (k == 's' ? 4 : 8);
        wr16(ent, (uint32_t)(at >> 8)); wr16(ent + 2, (uint32_t)sz); if (k == 'v') wr32(nz + 16 + 16 * i + 12, rd32(data) >> 8);
        r = replace_file((uint32_t)id, nz, at + sz, cur_mod) ? 1 : -1; break;
    }
    free(tmp); if (r) free(data); return r;
}

static int good_name(const char *rel) {                                    /* what the name table can hold: ASCII, 127 letters per part */
    int l = 0; for (; *rel; rel++) { if (*rel == '/') { l = 0; continue; } if ((unsigned char)*rel < 0x20 || (unsigned char)*rel > 0x7E || ++l > 127) return 0; }
    return 1;
}
/* what the game's memory has room for: a map's script 32 KB, a script of a fight 8 KB (some of its own are bigger) */
static size_t script_room(const char *path, size_t rom_size) { size_t r = !_strnicmp(path, "script/bat/", 11) ? 0x2000 : 0x8000; return rom_size > r ? rom_size : r; }
static size_t rom_size(int id) { size_t n = 0; if (id >= 0) free(rom_file((uint32_t)id, &n)); return n; }
static int is_script(const char *path) { size_t l = strlen(path); return l > 10 && !_strnicmp(path, "script/", 7) && !_stricmp(path + l - 3, ".sb"); }
static int new_file(const char *rel, uint8_t *data, size_t sz) {           /* a file the game does not have; takes data */
    for (int i = 0; i < nnewf; i++) if (!_stricmp(newf[i].path, rel)) { if (newf[i].r.owner != cur_mod) g_mods[newf[i].r.owner].lost++; place(&newf[i].r, data, sz, cur_mod); return 1; }
    clothes_added(rel);
    NewFile *nf = realloc(newf, (nnewf + 1) * sizeof *newf); if (nf) newf = nf;
    char *pc = malloc(strlen(rel) + 1); if (!nf || !pc) { free(data); free(pc); return 0; }
    strcpy(pc, rel); memset(&newf[nnewf], 0, sizeof *newf); newf[nnewf].path = pc; place(&newf[nnewf++].r, data, sz, cur_mod); return 1;
}
static int is_diff(const char *rel) { size_t l = strlen(rel); return l > 5 && !_stricmp(rel + l - 5, ".diff"); }
static void add_file(const char *full, const char *rel, void *ud) {
    (void)ud; ModInfo *m = &g_mods[cur_mod]; char plain[600]; int diff = is_diff(rel);
    if (diff) {                                                             /* only the changes to a file of the game (moddiff.h); the whole file beside it wins */
        char whole[1024]; snprintf(whole, sizeof whole, "%.*s", (int)strlen(full) - 5, full); FILE *f = fopen(whole, "rb"); if (f) { fclose(f); return; }
        snprintf(plain, sizeof plain, "%.*s", (int)strlen(rel) - 5, rel); rel = plain;
    }
    const char *base = strrchr(rel, '/'); base = base ? base + 1 : rel;
    if (!_stricmp(base, "thumbs.db") || !_stricmp(base, "desktop.ini")) return;       /* Windows' own */
    int id = fs_lookup(rel);
    if (id >= 0) m->nfiles++;
    if (!cur_load) { if (id < 0) m->nnew++; return; }
    size_t sz; uint8_t *data = read_whole(full, 0x2000000, &sz);
    if (data && diff) {
        char from[256]; size_t n = 0; int b = diff_base(data, sz, from) ? fs_lookup(from) : -1; uint8_t *old = b >= 0 ? rom_file((uint32_t)b, &n) : NULL, *now = old ? diff_apply(data, sz, old, n, &sz) : NULL;
        free(old); free(data); data = now; if (!data) { problem(m, "Damaged, or made for the other release of the game: ", rel); return; }
    }
    if (!data || total_bytes + sz > 0x20000000u) { free(data); problem(m, "A file cannot be read or is too big: ", rel); return; }
    if (is_script(rel) && sz > script_room(rel, rom_size(id))) { free(data); problem(m, "The game has no room for a script this big (32 KB, in fights 8 KB): ", rel); return; }
    if (id >= 0) { if (repl_at[id]) g_mods[repl[repl_at[id] - 1].owner].lost++; replace_file((uint32_t)id, data, sz, cur_mod); return; }
    int e = effect_file(rel, data, sz); if (e) { m->nfiles++; if (e < 0) problem(m, "This effect is too big (64 KB at most): ", rel); return; }
    m->nnew++;
    if (!good_name(rel)) { free(data); problem(m, "The game cannot find a file with this name (only plain letters): ", rel); return; }
    new_file(rel, data, sz);
}

/* tables/<table>.tsv: into the battle data of every language; tables/<language>/<table>.tsv: of that language only */
static const char *const langs[] = { "EN", "FR", "GR", "IT", "SP", "US" };
#define NLANG 6
/* tables/boss_moves.tsv and enemy_moves.tsv: "row <tab> like": the attacks of a line of boss_param / enemy_param are those of another ("38", or
   "enemy 12" / "boss 38" out of the other table). They are not in the battle data but in two files with 6 / 4 attacks of 5 hits of 30 bytes per
   line; a line without them hits nothing. */
static const uint8_t *moves_now(int boss, size_t *n, uint8_t **tmp) {
    *tmp = NULL; int id = fs_lookup(boss ? "btl/ene/bossEff.bin" : "btl/ene/eneEff.bin"); return id < 0 ? NULL : file_now((uint32_t)id, n, tmp);
}
static void add_moves(ModInfo *m, const char *rel, int boss, char *t) {
    const size_t rec[2] = { 600, 900 }; size_t n[2]; uint8_t *tmp[2]; const uint8_t *cur[2]; for (int i = 0; i < 2; i++) cur[i] = moves_now(i, &n[i], &tmp[i]);
    size_t nn = cur[boss] ? n[boss] : 0; uint8_t *neu = cur[0] && cur[1] && nn ? malloc(nn) : NULL; char e2[200] = ""; int cells = 0, line = 1;
    if (neu) memcpy(neu, cur[boss], nn); else snprintf(e2, sizeof e2, "tables/%.80s: this game has no such file", rel);
    for (char *p = t + (strncmp(t, "\xEF\xBB\xBF", 3) ? 0 : 3), *next; neu && *p; p = next, line++) {
        char *e = p + strcspn(p, "\n"); next = *e ? e + 1 : e; *e = 0; p = trim(p); if (!*p || *p == '#' || !_strnicmp(p, "row", 3)) continue;
        char *z; long row = strtol(p, &z, 10); int from = boss; char *q = z + strspn(z, " \t"); int ok = z > p && q > z;
        if (!_strnicmp(q, "boss ", 5)) { from = 1; q += 5; } else if (!_strnicmp(q, "enemy ", 6)) { from = 0; q += 6; }
        long like = ok ? strtol(q, &z, 10) : -1; ok = ok && z > q && !*z;
        if (!ok || row < 0 || like < 0 || (size_t)row >= nn / rec[boss] || (size_t)like >= n[from] / rec[from]) { snprintf(e2, sizeof e2, "tables/%.80s: line %d: two lines of the tables expected, such as \"44\" and \"38\" or \"enemy 12\"", rel, line); break; }
        uint8_t *to = neu + (size_t)row * rec[boss]; uint8_t mv[900]; memcpy(mv, (from == boss ? neu : cur[from]) + (size_t)like * rec[from], rec[from]);      /* (a line set further up counts) */
        memset(to, 0, rec[boss]); memcpy(to, mv, rec[from] < rec[boss] ? rec[from] : rec[boss]);
        cells++;
    }
    if (e2[0]) problem(m, "", e2);
    if (cells && replace_file((uint32_t)fs_lookup(boss ? "btl/ene/bossEff.bin" : "btl/ene/eneEff.bin"), neu, nn, cur_mod)) m->ncells += cells; else if (!cells) free(neu);
    free(tmp[0]); free(tmp[1]);
}
static void add_table(const char *full, const char *rel, void *ud) {
    (void)ud; ModInfo *m = &g_mods[cur_mod]; size_t l = strlen(rel); if (l < 5 || _stricmp(rel + l - 4, ".tsv")) return;
    m->nedits++; if (!cur_load) return;
    const char *base = strrchr(rel, '/'); int only = -1;
    if (base) { for (int i = 0; i < NLANG; i++) if (strlen(langs[i]) == (size_t)(base - rel) && !_strnicmp(rel, langs[i], (size_t)(base - rel))) only = i; if (only < 0) { problem(m, "Not a language folder (EN, FR, GR, IT, SP, US): tables/", rel); return; } base++; } else base = rel;
    char table[80]; snprintf(table, sizeof table, "%.*s", (int)(strlen(base) - 4), base);
    size_t tn; uint8_t *tsv = read_whole(full, 0x400000, &tn); if (!tsv) { problem(m, "Cannot be read: tables/", rel); return; }
    if (!_stricmp(table, "boss_moves") || !_stricmp(table, "enemy_moves")) { if (only >= 0) problem(m, "This table is the same for all languages, it belongs directly into tables/: tables/", rel); else add_moves(m, rel, tolower((unsigned char)table[0]) == 'b', (char *)tsv); free(tsv); return; }
    int ids[NLANG]; Blob o[NLANG];                                         /* the ROM's own files: what a cell is compared with */
    for (int i = 0; i < NLANG; i++) { char p[64]; snprintf(p, sizeof p, "btl/bdat/%s/bdat.bin", langs[i]); ids[i] = fs_lookup(p); o[i].n = 0; o[i].d = ids[i] < 0 ? NULL : rom_file((uint32_t)ids[i], &o[i].n); }
    for (int i = 0; i < NLANG; i++) {
        if (ids[i] < 0 || !o[i].d || (only >= 0 && only != i)) continue;
        Blob ord[NLANG]; int k = 0; ord[k++] = o[i]; if (only < 0) for (int j = 0; j < NLANG; j++) if (j != i && o[j].d) ord[k++] = o[j];
        size_t n, nn; uint8_t *tmp; const uint8_t *cur = file_now((uint32_t)ids[i], &n, &tmp); char err[180] = "cannot be read"; int cells = 0;
        uint8_t *neu = cur ? tab_apply(cur, n, ord, k, langs[i], only >= 0, table, (char *)tsv, tn, &nn, &cells, err, sizeof err) : NULL; free(tmp);
        if (!neu) { problem(m, "", err); break; }
        if (cells) replace_file((uint32_t)ids[i], neu, nn, cur_mod); else free(neu);
        m->ncells += cells;
    }
    for (int i = 0; i < NLANG; i++) free((void *)o[i].d);
    free(tsv);
}

/* texts/<language>.txt (or texts/<language>/<any name>.txt): "[cf1/c00/c0001_00.sb]" and lines "number = text", as "dbzpack texts" writes them */
static void flush_texts(ModInfo *m, const char *lang, const char *script, const int *num, char *const *text, int n) {
    if (!n) return;
    char p[400]; snprintf(p, sizeof p, "script/%s/%s", lang, script); int id = fs_lookup(p); if (id < 0) { problem(m, "The game has no script ", p); return; }
    size_t cn, on = 0, nn; uint8_t *tmp, *orig = rom_file((uint32_t)id, &on); const uint8_t *cur = file_now((uint32_t)id, &cn, &tmp); int cells; char err[140] = "cannot be read", e2[190];
    uint8_t *neu = cur && orig ? sb_apply(cur, cn, (Blob){ orig, on }, num, text, n, &nn, &cells, err, sizeof err) : NULL; free(tmp); free(orig);
    if (!neu) { snprintf(e2, sizeof e2, "%s: %s", script, err); problem(m, "", e2); return; }
    if (cells && nn > script_room(p, on)) { free(neu); snprintf(e2, sizeof e2, "%s: with these texts it is too big for the game (32 KB, in fights 8 KB)", script); problem(m, "", e2); return; }
    if (cells) { replace_file((uint32_t)id, neu, nn, cur_mod); m->ncells += cells; } else free(neu);
}
static void add_texts(const char *full, const char *rel, void *ud) {
    (void)ud; ModInfo *m = &g_mods[cur_mod]; size_t l = strlen(rel); if (l < 6 || _stricmp(rel + l - 4, ".txt")) return;
    m->nedits++; if (!cur_load) return;
    const char *lang = NULL; for (int i = 0; i < NLANG; i++) if (!_strnicmp(rel, langs[i], 2) && (rel[2] == '/' || l == 6)) lang = langs[i];
    if (!lang) { problem(m, "The name must be a language (EN, FR, GR, IT, SP, US): texts/", rel); return; }
    size_t tn; char *t = (char *)read_whole(full, 0x4000000, &tn); if (!t) { problem(m, "Cannot be read: texts/", rel); return; }
    char script[300] = ""; int n = 0, cap = 0, *num = NULL; char **text = NULL;
    for (char *p = t + (tn >= 3 && !memcmp(t, "\xEF\xBB\xBF", 3) ? 3 : 0), *next; *p; p = next) {
        char *e = p + strcspn(p, "\n"); next = *e ? e + 1 : e; *e = 0; if (e > p && e[-1] == '\r') e[-1] = 0;
        if (*p == '#' || !p[strspn(p, " \t")]) continue;
        if (*p == '[') { flush_texts(m, lang, script, num, text, n); n = 0; char *q = strrchr(p, ']'); if (q) *q = 0; snprintf(script, sizeof script, "%s", p + 1); for (q = script; *q; q++) if (*q == '\\') *q = '/'; continue; }
        char *z; long v = strtol(p, &z, 10); char *q = z + strspn(z, " \t");
        if (z == p || *q != '=' || v < 0 || v > 1000000 || !script[0]) { problem(m, "A line that is not \"number = text\" in texts/", rel); continue; }
        if (n == cap) { cap = cap ? cap * 2 : 256; int *a = realloc(num, cap * sizeof *num); if (a) num = a; char **b = realloc(text, cap * sizeof *text); if (b) text = b; if (!a || !b) { n = 0; break; } }
        num[n] = (int)v; text[n++] = q + 1 + (q[1] == ' ');
    }
    flush_texts(m, lang, script, num, text, n); free(num); free(text); free(t);
}

/* scripts/<any name>.txt: "[script/EN/cf0/kam/kam01_00.sb]" (* and ? stand for any letters; several such lines belong together), then what
   changes in these scripts (modscript.c). A path the game does not have is a new script, with * for the language one for each. */
static int fits(const char *p, const char *t) {
    for (; *p; p++, t++) { if (*p == '*') { while (*p == '*') p++; if (!*p) return 1; for (; *t; t++) if (fits(p, t)) return 1; return 0; } if (!*t || (*p != '?' && tolower((unsigned char)*p) != tolower((unsigned char)*t))) return 0; }
    return !*t;
}
#define PATHS 64
static void script_part(ModInfo *m, const char *rel, char (*path)[260], int npath, const char *text, int line) {
    int done = 0, parts, matched = 0; char err[170], miss[170] = "", e2[300];
    for (int q = 0; q < npath; q++) {
        int wild = strpbrk(path[q], "*?") != NULL, any = 0;
        /* script/<any language>/... with a main of its own and no such script in the game: a new one for every language that has none yet (the others stay) */
        const char *own = text; while (own && strncmp(own, "function main", 13)) own = (own = strchr(own, '\n')) ? own + 1 : NULL;
        int every = own && !strncmp(path[q], "script/*/", 9) && !strpbrk(path[q] + 9, "*?") && is_script(path[q]), made = 0; char home[64], (*one)[260];
        for (uint32_t k = 0; every && k < nby_name; k++) if (fits(path[q], fpath[by_name[k]])) every = 0;
        if (every && !(one = malloc(sizeof *one))) return;
        for (int l = 0; every && l < NLANG; l++) {
            snprintf(home, sizeof home, "script/%s/cf0/kam/kam01_00.sb", langs[l]); snprintf(*one, sizeof *one, "script/%s/%s", langs[l], path[q] + 9);
            int skip = fs_lookup(home) < 0; for (int k = 0; k < nnewf && !skip; k++) skip = !_stricmp(newf[k].path, *one);
            if (!skip) { int had = nnewf; script_part(m, rel, one, 1, text, line); if (nnewf == had) { free(one); return; } made = 1; }      /* (what is wrong is said already) */
        }
        if (every) free(one);
        if (made) { done++; matched = 1; continue; }
        for (uint32_t k = 0; k < nby_name + (uint32_t)nnewf; k++) {
            int nw = (int)k - (int)nby_name, id = nw < 0 ? (int)by_name[k] : -1; const char *f = nw < 0 ? fpath[id] : newf[nw].path; if (!is_script(f) || !fits(path[q], f)) continue;
            int twice = 0; for (int o = 0; o < q && !twice; o++) twice = fits(path[o], f); any = 1; if (twice) continue; matched = 1;
            size_t n, nn; uint8_t *tmp = NULL, *neu; const uint8_t *cur = nw < 0 ? file_now((uint32_t)id, &n, &tmp) : (n = newf[nw].r.size, newf[nw].r.data);
            snprintf(err, sizeof err, "cannot be read"); int r = cur ? ms_apply(cur, n, text, line, rt_ram(), 0x200000, &neu, &nn, &parts, err, sizeof err) : MS_ERROR; free(tmp);
            if (r == MS_NO_FUNCTION && (wild || npath > 1)) { if (!miss[0]) snprintf(miss, sizeof miss, "%s", err); continue; }     /* some of many scripts may lack it */
            if (r == MS_OK && nn > script_room(f, rom_size(id))) { free(neu); r = MS_ERROR; snprintf(err, sizeof err, "the script gets too big for the game (32 KB, in fights 8 KB)"); }
            if (r != MS_OK) { snprintf(e2, sizeof e2, "scripts/%.80s: %s (%.60s)", rel, err, f); problem(m, "", e2); return; }
            if (nw < 0) replace_file((uint32_t)id, neu, nn, cur_mod); else place(&newf[nw].r, neu, nn, cur_mod);
            m->ncells += parts; done++;
        }
        if (any) continue;
        if (wild || !is_script(path[q])) { snprintf(e2, sizeof e2, "scripts/%.80s: the game has no script %.100s", rel, path[q]); problem(m, "", e2); return; }
        size_t nn; uint8_t *neu; int r = ms_apply(NULL, 0, text, line, rt_ram(), 0x200000, &neu, &nn, &parts, err, sizeof err);
        if (r == MS_OK && (nn > script_room(path[q], 0) || !good_name(path[q]))) { free(neu); r = MS_ERROR; snprintf(err, sizeof err, "too big for the game, or a name it cannot find"); }
        if (r != MS_OK) { snprintf(e2, sizeof e2, "scripts/%.80s: %s (%.60s: not a script of the game, so a new one)", rel, err, path[q]); problem(m, "", e2); return; }
        if (new_file(path[q], neu, nn)) { m->ncells += parts; done++; matched = 1; }
    }
    if (matched && !done && miss[0]) { snprintf(e2, sizeof e2, "scripts/%.80s: %s", rel, miss); problem(m, "", e2); }
}
static void add_script(const char *full, const char *rel, void *ud) {
    (void)ud; ModInfo *m = &g_mods[cur_mod]; size_t l = strlen(rel); if (l < 5 || _stricmp(rel + l - 4, ".txt")) return;
    m->nedits++; if (!cur_load) return;
    size_t tn; char *t = (char *)read_whole(full, 0x400000, &tn), e2[200]; if (!t) { problem(m, "Cannot be read: scripts/", rel); return; }
    char (*path)[260] = malloc(PATHS * sizeof *path); int np = 0, line = 1, first = 0; char *part = NULL; if (!path) { free(t); return; }
    for (char *p = t + (tn >= 3 && !memcmp(t, "\xEF\xBB\xBF", 3) ? 3 : 0); ; line++) {
        char *e = p + strcspn(p, "\n"); int head = *p == '[' || !*p;
        if (head && part) { char keep = *p; *p = 0; script_part(m, rel, path, np, part, first); *p = keep; part = NULL; np = 0; }
        if (!*p) break;
        if (head) {
            char *z = memchr(p, ']', (size_t)(e - p)); if (!z || z - p > 250 || np == PATHS) { snprintf(e2, sizeof e2, "scripts/%.80s: line %d: [path of a script] expected", rel, line); problem(m, "", e2); np = 0; break; }
            *z = 0; char *q = path[np++]; snprintf(q, sizeof *path, "%s", trim(p + 1)); for (; *q; q++) if (*q == '\\') *q = '/';
        } else if (!part && p[strspn(p, " \t\r")] != '\n' && p[strspn(p, " \t\r")] && *p != '#') {
            if (!np) { snprintf(e2, sizeof e2, "scripts/%.80s: line %d: a [path of a script] must come first", rel, line); problem(m, "", e2); break; }
            part = p; first = line;
        }
        if (!*e) { p = e; line--; } else p = e + 1;
    }
    free(path); free(t);
}

/* sprites/<any name>.txt: "[btl/ene/ene010_01.chr]" changes that sprite, "[btl/ene/ene010_09.chr = btl/ene/ene010_01.chr]" makes a new one that
   starts as a copy; below it the changes (modsprite.c) */
static void sprite_part(ModInfo *m, const char *rel, char *head, const char *text, int line) {
    char err[170], e2[300]; for (char *q = head; *q; q++) if (*q == '\\') *q = '/';
    char *eq = strchr(head, '='), *to = trim(head), *from = to; if (eq) { *eq = 0; to = trim(head); from = trim(eq + 1); }
    size_t n, nn, l = strlen(to); int id = fs_lookup(from), nw = -1, parts; for (int i = 0; i < nnewf; i++) if (!_stricmp(newf[i].path, from)) nw = i;
    if (id < 0 && nw < 0) { snprintf(e2, sizeof e2, "sprites/%.80s: line %d: the game has no file %.100s", rel, line - 1, from); problem(m, "", e2); return; }
    if (l < 5 || _stricmp(to + l - 4, ".chr") || !good_name(to) || (eq && fs_lookup(to) >= 0)) { snprintf(e2, sizeof e2, "sprites/%.80s: line %d: %.100s %s", rel, line - 1, to, eq && fs_lookup(to) >= 0 ? "is a file of the game: a copy needs a name of its own" : "is not a name for a sprite (.chr)"); problem(m, "", e2); return; }
    uint8_t *tmp = NULL; const uint8_t *cur = id >= 0 ? file_now((uint32_t)id, &n, &tmp) : (n = newf[nw].r.size, newf[nw].r.data);
    snprintf(err, sizeof err, "cannot be read"); uint8_t *neu = cur ? sp_apply(cur, n, text, line, &nn, &parts, err, sizeof err) : NULL; free(tmp);
    if (!neu) { snprintf(e2, sizeof e2, "sprites/%.80s: %s (%.60s)", rel, err, to); problem(m, "", e2); return; }
    if (err[0]) { snprintf(e2, sizeof e2, "sprites/%.80s: %s (%.60s)", rel, err, to); problem(m, "", e2); }
    if (!eq && id >= 0) { if (replace_file((uint32_t)id, neu, nn, cur_mod)) m->ncells += parts; } else if (new_file(to, neu, nn)) m->ncells += parts + (eq != NULL);
}
static void add_sprite(const char *full, const char *rel, void *ud) {
    (void)ud; ModInfo *m = &g_mods[cur_mod]; size_t l = strlen(rel); if (l < 5 || _stricmp(rel + l - 4, ".txt")) return;
    m->nedits++; if (!cur_load) return;
    size_t tn; char *t = (char *)read_whole(full, 0x400000, &tn), e2[200]; if (!t) { problem(m, "Cannot be read: sprites/", rel); return; }
    char head[300] = "", *part = NULL; int line = 1, first = 0;
    for (char *p = t + (tn >= 3 && !memcmp(t, "\xEF\xBB\xBF", 3) ? 3 : 0); ; line++) {
        if (part && (*p == '[' || !*p)) { char keep = *p; *p = 0;
            for (char *h = head, *c; h; h = c) { if ((c = strchr(h, ','))) *c++ = 0; sprite_part(m, rel, h, part, first); }      /* [a.chr, b.chr]: the same for each */
            *p = keep; part = NULL; }
        if (!*p) break;
        char *e = p + strcspn(p, "\n"), *w = p + strspn(p, " \t\r");
        if (*p == '[') {
            char *z = memchr(p, ']', (size_t)(e - p)); if (!z || z - p > 280) { snprintf(e2, sizeof e2, "sprites/%.80s: line %d: [path of a sprite] expected", rel, line); problem(m, "", e2); break; }
            snprintf(head, sizeof head, "%.*s", (int)(z - p - 1), p + 1); part = *e ? e + 1 : e; first = line + 1;
        } else if (!part && *w && *w != '\n' && *w != '#') { snprintf(e2, sizeof e2, "sprites/%.80s: line %d: a [path of a sprite] must come first", rel, line); problem(m, "", e2); break; }
        p = *e ? e + 1 : e;
    }
    free(t);
}

/* forms/<any name>.txt: a transformation (forms.c) */
static int form_mod = -1;
static void add_form(const char *full, const char *rel, void *ud) {
    (void)ud; ModInfo *m = &g_mods[cur_mod]; size_t l = strlen(rel), tn; if (l < 5 || _stricmp(rel + l - 4, ".txt")) return;
    m->nedits++; if (!cur_load) return;
    char *t = (char *)read_whole(full, 0x10000, &tn), err[170], e2[300]; if (!t) { problem(m, "Cannot be read: forms/", rel); return; }
    int n = forms_read(t, 1, err, sizeof err); free(t);
    if (n < 0) { snprintf(e2, sizeof e2, "forms/%.80s: %s", rel, err); problem(m, "", e2); } else { m->ncells += n; form_mod = cur_mod; }
}
static void add_auras(void) {                                              /* after all mods: their colours come into the effects every fight has loaded */
    static const char *const name[3] = { "ef/esp/pe001.esp", "ef/esp/pe001.evd", "ef/esp/pe000.esp" }; const uint8_t *d[3]; uint8_t *tmp[3] = { 0 }, *o[2] = { 0 }; size_t n[3], no[2]; int ok = 1, id[3];
    if (form_mod < 0 || !forms_want_auras()) return;
    for (int i = 0; i < 3 && ok; i++) ok = (id[i] = fs_lookup(name[i])) >= 0 && (d[i] = file_now((uint32_t)id[i], &n[i], &tmp[i]));
    int made = ok ? forms_auras(d[0], n[0], d[1], n[1], d[2], n[2], &o[0], &no[0], &o[1], &no[1]) : 0; ok = made != 0;
    for (int i = 0; i < 3; i++) free(tmp[i]);
    if (ok) for (int i = 0; i < 2; i++) ok &= replace_file((uint32_t)id[i], o[i], no[i], form_mod);
    if (ok && made == 2) problem(&g_mods[form_mod], "Too many auras in different colours: some forms keep the red flames.", "");
    if (!ok) problem(&g_mods[form_mod], "The aura of its form could not be made from the game's effects.", "");
}

/* ---- both tables again, with the new files. The ids of the ROM's files stay; a folder that gets files has all its ids in one row again at the
   end of the FAT (the format wants the files of a folder one after the other), with copies of the entries of its old files. ---- */
typedef struct { char *path; uint8_t *names; uint32_t n; uint32_t first, count, parent; int grown; } Dir;      /* path "" or "btl/ene"; names: the folder's part of the FNT without its 0 */
static Dir *dirs; static uint32_t ndirs;
static int dir_add(const char *path, uint32_t parent) {
    if (ndirs >= 0xFFF) return -1;
    Dir *nd = realloc(dirs, (ndirs + 1) * sizeof *dirs); if (!nd) return -1; dirs = nd; memset(&dirs[ndirs], 0, sizeof *dirs);
    if (!(dirs[ndirs].path = malloc(strlen(path) + 1))) return -1; strcpy(dirs[ndirs].path, path); dirs[ndirs].parent = parent; return (int)ndirs++;
}
static int dir_entry(Dir *d, const char *name, int sub) {                  /* one more name in a folder; sub: the folder's number, -1 = a file */
    size_t l = strlen(name); uint8_t *n = realloc(d->names, d->n + l + 3); if (!n) return 0; d->names = n; n += d->n;
    n[0] = (uint8_t)(l | (sub >= 0 ? 0x80 : 0)); memcpy(n + 1, name, l); d->n += (uint32_t)l + 1; if (sub >= 0) { wr16(d->names + d->n, 0xF000u + (uint32_t)sub); d->n += 2; } return 1;
}
static int dirs_read(unsigned dir, const char *path, int depth) {
    uint32_t i = dir & 0xFFF; if (depth > 32 || i >= ndirs || dirs[i].path) return 0;
    const uint8_t *e = fnt + i * 8; uint32_t off = rd32(e), o = off; Dir *d = &dirs[i];
    if (!(d->path = malloc(strlen(path) + 1))) return 0; strcpy(d->path, path); d->first = rd16(e + 4); d->parent = i ? rd16(e + 6) & 0xFFF : 0;
    while (o < fnt_size && fnt[o]) {
        unsigned b = fnt[o], len = b & 0x7F; char sub[512]; if (o + 1 + len + (b & 0x80 ? 2 : 0) >= fnt_size) return 0;
        snprintf(sub, sizeof sub, "%s%s%.*s", path, *path ? "/" : "", (int)len, (const char *)fnt + o + 1); o += 1 + len;
        if (b & 0x80) { if (!dirs_read(rd16(fnt + o), sub, depth + 1)) return 0; o += 2; } else dirs[i].count++;
    }
    if (o >= fnt_size || !(dirs[i].names = malloc(o - off + 1))) return 0; memcpy(dirs[i].names, fnt + off, o - off); dirs[i].n = o - off; return 1;
}
static int dir_for(const char *path) {                                     /* the folder's number; made (with those above it) when it is new */
    for (uint32_t i = 0; i < ndirs; i++) if (!_stricmp(dirs[i].path, path)) return (int)i;
    char up[512]; snprintf(up, sizeof up, "%s", path); char *s = strrchr(up, '/'); if (s) *s = 0; else up[0] = 0;
    int p = dir_for(up); if (p < 0) return -1;
    int me = dir_add(path, (uint32_t)p); return me < 0 || !dir_entry(&dirs[p], s ? path + (s - up) + 1 : path, me) ? -1 : me;
}
static int build_tables(void) {
    ndirs = rd16(fnt + 6); if (!ndirs || ndirs > 0xFFF || ndirs * 8 > fnt_size || !(dirs = calloc(ndirs, sizeof *dirs)) || !dirs_read(0xF000, "", 0)) return 0;
    for (uint32_t i = 0; i < ndirs; i++) if (!dirs[i].path) return 0;
    int *of = malloc(nnewf * sizeof *of); if (!of) return 0;
    for (int i = 0; i < nnewf; i++) {
        char d[512]; snprintf(d, sizeof d, "%s", newf[i].path); char *s = strrchr(d, '/'); if (s) *s = 0; else d[0] = 0;
        if ((of[i] = dir_for(d)) < 0 || !dir_entry(&dirs[of[i]], s ? newf[i].path + (s - d) + 1 : newf[i].path, -1)) { free(of); return 0; }
        dirs[of[i]].grown = 1;
    }
    uint32_t total = nfiles_rom, bytes = ndirs * 8;
    for (uint32_t i = 0; i < ndirs; i++) { bytes += dirs[i].n + 1; if (dirs[i].grown) total += dirs[i].count; }
    total += (uint32_t)nnewf; if (total > 0xF000 || bytes > 0x400000) { free(of); return 0; }
    uint8_t *a = calloc(total, 8), *b = calloc(1, bytes); if (!a || !b) { free(a); free(b); free(of); return 0; }
    memcpy(a, fat, fat_size); uint32_t id = nfiles_rom, off = ndirs * 8;
    for (uint32_t i = 0; i < ndirs; i++) {
        Dir *d = &dirs[i];
        if (d->grown) {
            uint32_t was = d->first; d->first = id;
            for (uint32_t k = 0; k < d->count; k++, id++) if (was + k < nfiles_rom) memcpy(a + id * 8, fat + (was + k) * 8, 8);
            for (int k = 0; k < nnewf; k++) if (of[k] == (int)i) { newf[k].id = id; wr32(a + id * 8, newf[k].r.addr); wr32(a + id * 8 + 4, newf[k].r.addr + newf[k].r.size); id++; }
        }
        wr32(b + i * 8, off); wr16(b + i * 8 + 4, d->first); wr16(b + i * 8 + 6, i ? 0xF000u + d->parent : ndirs);
        memcpy(b + off, d->names, d->n); off += d->n + 1;
    }
    free(of); fat2 = a; fat2_size = total * 8; fnt2 = b; fnt2_size = bytes; return 1;
}
static int by_addr(const void *a, const void *b) { uint32_t x = ((const Repl *)a)->addr, y = ((const Repl *)b)->addr; return x < y ? -1 : x > y; }

int rt_mods_apply(FILE *rom) {
    rom_f = rom; if (!rom || !g_nmods) return 0;
    if (!fs_read()) { fprintf(stderr, "mods: the ROM's file table cannot be read\n"); return 0; }
    fseek(rom, 0, SEEK_END); long rs = ftell(rom); fseek(rom, 0, SEEK_SET);
    next_addr = ((uint32_t)rs + 0xFFFFu) & ~0xFFFFu;                 /* mod files live past the end of the ROM file */
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < g_nmods; i++) {      /* all files first, then the changes to tables and texts on top of them */
        ModInfo *m = &g_mods[i]; char d[1000]; cur_mod = i; cur_load = m->enabled && m->ok;
        if (!pass) { m->nfiles = m->nnew = m->lost = m->nedits = m->ncells = 0; snprintf(d, sizeof d, "%s/%s/data", mods_dir, m->folder); walk(d, "", 0, 1, add_file, NULL); continue; }
        snprintf(d, sizeof d, "%s/%s/sprites", mods_dir, m->folder); walk(d, "", 0, 1, add_sprite, NULL);
        snprintf(d, sizeof d, "%s/%s/tables", mods_dir, m->folder); walk(d, "", 0, 1, add_table, NULL);
        snprintf(d, sizeof d, "%s/%s/texts", mods_dir, m->folder); walk(d, "", 0, 1, add_texts, NULL);
        snprintf(d, sizeof d, "%s/%s/scripts", mods_dir, m->folder); walk(d, "", 0, 1, add_script, NULL);
        snprintf(d, sizeof d, "%s/%s/forms", mods_dir, m->folder); walk(d, "", 0, 1, add_form, NULL);
        int any = m->nfiles + m->nnew + m->nedits;
        m->loaded = cur_load && any > 0; if (m->ok && !any) problem(m, "It has no files in data, sprites, tables, texts, scripts or forms.", "");
        if (m->loaded) active++;
    }
    add_auras();
    if (nnewf && !build_tables()) {
        fprintf(stderr, "mods: the file table cannot be extended\n"); for (int i = 0; i < nnewf; i++) problem(&g_mods[newf[i].r.owner], "Its new files could not be added: too many files.", "");
        nnewf = 0;
    }
    if (nnewf) { uint8_t *h = rt_ram() + 0x3FFE00 + 0x40; wr32(h, TAB_FNT); wr32(h + 4, fnt2_size); wr32(h + 8, TAB_FAT); wr32(h + 12, fat2_size); }
    sorted = malloc((nrepl + nnewf + 1) * sizeof *sorted);
    if (sorted) { for (int i = 0; i < nrepl; i++) sorted[nsorted++] = repl[i]; for (int i = 0; i < nnewf; i++) sorted[nsorted++] = newf[i].r; qsort(sorted, nsorted, sizeof *sorted, by_addr); }
    for (int i = 0; i < g_nmods; i++) {
        ModInfo *m = &g_mods[i];
        fprintf(stderr, "mods: %s \"%s\" %s: %d files replaced, %d new, %d tables / texts / scripts / sprites (%d changes)%s%s\n", m->folder, m->name, m->loaded ? "loaded" : !m->enabled ? "off" : "not loaded",
                m->nfiles, m->nnew, m->nedits, m->ncells, m->problem[0] ? " - " : "", m->problem);
    }
    return nsorted;
}
void rt_mods_after_load(void) {
    uint8_t *m = rt_ram(), *h = m + 0x3FFE40; if (!nnewf && rd32(h) != TAB_FNT) return;
    if (!fs_read()) return;
    uint32_t o_fnt = rd32(rom_tab), o_fat = rd32(rom_tab + 8), a_fnt = nnewf ? TAB_FNT : o_fnt, a_fat = nnewf ? TAB_FAT : o_fat;
    if (nnewf) { wr32(h, a_fnt); wr32(h + 4, fnt2_size); wr32(h + 8, a_fat); wr32(h + 12, fat2_size); } else memcpy(h, rom_tab, 16);
    /* the game's file system keeps them too: place and size of the FAT, of the FNT, then both places again */
    for (uint32_t i = 0; i + 24 <= 0x380000; i += 4) {
        uint8_t *p = m + i; uint32_t f = rd32(p); if (f != o_fat && f != TAB_FAT) continue;
        uint32_t n = rd32(p + 8); if ((n != o_fnt && n != TAB_FNT) || rd32(p + 16) != f || rd32(p + 20) != n) continue;
        wr32(p, a_fat); wr32(p + 4, nnewf ? fat2_size : fat_size); wr32(p + 8, a_fnt); wr32(p + 12, nnewf ? fnt2_size : fnt_size); wr32(p + 16, a_fat); wr32(p + 20, a_fnt);
    }
}
int rt_mods_active(void) { return active; }

/* ---- sharing: what of a file in data/ goes into the zip ---- */
static const char *ext_of(const char *p) { const char *b = strrchr(p, '/'), *e = strrchr(b ? b : p, '.'); return e ? e : ""; }
static uint8_t *best_diff(uint32_t id, const uint8_t *data, size_t sz, uint8_t *best, size_t *n, size_t *own) {      /* takes best, gives the smaller one back */
    size_t on, dn, dw; uint8_t *old = rom_file(id, &on), *d = old ? diff_make(fpath[id], old, on, data, sz, &dn, &dw) : NULL; free(old);
    if (d && (!best || dw < *own)) { free(best); *n = dn; *own = dw; return d; }
    free(d); return best;
}
/* The files of the game with this ending that have the most in common with the data, wherever they are: a mod often holds a changed copy of another file */
static void nearest(const char *ext, const uint8_t *data, size_t sz, int best[3]) {
    enum { B = 20 }; uint8_t *set = calloc(1, (1u << B) / 8); uint32_t score[3] = { 0 }; best[0] = best[1] = best[2] = -1; if (!set) return;
    #define KEY(p) (((rd32(p) ^ rd32((p) + 4) * 0x85EBCA77u) * 0x9E3779B1u) >> (32 - B))
    #define DULL(p) (rd32(p) == rd32((p) + 4))                             /* empty tiles are everywhere */
    for (size_t i = 0; i + 8 <= sz; i++) if (!DULL(data + i)) { uint32_t k = KEY(data + i); set[k >> 3] |= (uint8_t)(1 << (k & 7)); }
    for (uint32_t i = 0; i < nby_name; i++) {
        uint32_t id = by_name[i], s = 0; size_t n; if (_stricmp(ext_of(fpath[id]), ext)) continue;
        uint8_t *d = rom_file(id, &n); if (!d) continue;
        for (size_t k = 0; k + 8 <= n; k += 4) if (!DULL(d + k)) { uint32_t h = KEY(d + k); s += set[h >> 3] >> (h & 7) & 1; }
        free(d); for (int k = 0; k < 3; k++) if (s > score[k]) { for (int q = 2; q > k; q--) score[q] = score[q - 1], best[q] = best[q - 1]; score[k] = s; best[k] = (int)id; break; }
    }
    #undef KEY
    #undef DULL
    free(set);
}
int rt_mods_share(const char *rel, const uint8_t *data, size_t sz, uint8_t **out, size_t *n, size_t *own) {
    *out = NULL; *n = *own = 0; if (!fs_read()) return SHARE_NO;
    const char *e = ext_of(rel); int known = 0; if (!*e) return SHARE_NO;
    if (is_diff(rel)) { char from[256]; return diff_base(data, sz, from) ? SHARE_WHOLE : SHARE_NO; }
    for (uint32_t i = 0; i < nby_name && !known; i++) known = !_stricmp(ext_of(fpath[by_name[i]]), e);
    if (!known) return SHARE_NO;                                            /* the game has no files of this kind */
    int id = fs_lookup(rel), z = _strnicmp(rel, "ef/esd/", 7) ? -1 : fs_lookup("etc/pe.zea"), like[3]; uint8_t *d = NULL;      /* (effects lie in an archive) */
    if (id >= 0) { size_t on; uint8_t *o = rom_file((uint32_t)id, &on); int eq = o && on == sz && !memcmp(o, data, sz); free(o); if (eq) return SHARE_SAME; d = best_diff((uint32_t)id, data, sz, d, n, own); }
    if (z >= 0) d = best_diff((uint32_t)z, data, sz, d, n, own);
    if (!d || *own > sz / 16) { nearest(e, data, sz, like); for (int i = 0; i < 3; i++) if (like[i] >= 0 && like[i] != id) d = best_diff((uint32_t)like[i], data, sz, d, n, own); }
    if (id < 0 && (!d || *own > sz - sz / 4)) { free(d); *own = sz; return SHARE_WHOLE; }      /* nothing like it in the game: the author's own */
    if (!d) return SHARE_NO;
    *out = d; return SHARE_DIFF;
}

/* ---- sharing: texts/ and tables/ without what is just like the game's (somebody may have put everything dbzpack wrote into the mod) ---- */
typedef struct { char *d; size_t n, cap; } Str;
static void str_add(Str *s, const char *t, size_t n) {
    if (s->n + n + 1 > s->cap) { size_t c = (s->n + n + 1) * 2; char *d = realloc(s->d, c); if (!d) return; s->d = d; s->cap = c; }
    memcpy(s->d + s->n, t, n); s->n += n; s->d[s->n] = 0;
}
static int lang_at(const char *rel) { for (int i = 0; i < NLANG; i++) if (!_strnicmp(rel, langs[i], 2) && (rel[2] == '/' || rel[2] == '.')) return i; return -1; }
static void share_texts(const char *rel, const char *t, const char *end, Str *out) {
    int la = lang_at(rel), heading = 0; uint8_t *sb = NULL; size_t n = 0; const char *head = NULL; size_t headn = 0;
    for (const char *p = t, *e; p < end; p = e < end ? e + 1 : end) {
        if (!(e = memchr(p, '\n', (size_t)(end - p)))) e = end;
        char l[2000]; size_t k = (size_t)(e - p); if (k && p[k - 1] == '\r') k--; if (!k || *p == '#') continue;
        if (*p == '[') {
            char path[400]; snprintf(path, sizeof path, "script/%s/%.*s", la < 0 ? "" : langs[la], (int)(k > 300 ? 300 : k) - 1, p + 1); char *q = strrchr(path, ']'); if (q) *q = 0; for (q = path; *q; q++) if (*q == '\\') *q = '/';
            free(sb); int id = fs_lookup(path); sb = id < 0 ? NULL : rom_file((uint32_t)id, &n); head = p; headn = k; heading = 0; continue;
        }
        if (sb && k < sizeof l) {
            memcpy(l, p, k); l[k] = 0; char *z, err[140]; long v = strtol(l, &z, 10); z += strspn(z, " \t"); int num = (int)v, cells = 0; size_t nn;
            if (*z == '=') { char *x = z + 1 + (z[1] == ' '); uint8_t *r = sb_apply(sb, n, (Blob){ sb, n }, &num, &x, 1, &nn, &cells, err, sizeof err); free(r); if (r && !cells) continue; }
        }
        if (head && !heading) { str_add(out, head, headn); str_add(out, "\n", 1); heading = 1; }
        str_add(out, p, k); str_add(out, "\n", 1);
    }
    free(sb);
}
static int changes(const Blob *o, int only, const char *table, const char *t, size_t n) {      /* does this table file change anything? 1 also when it cannot be read */
    int any = 0;
    for (int i = 0; i < NLANG && !any; i++) {
        if (!o[i].d || (only >= 0 && only != i)) continue;
        Blob ord[NLANG]; int k = 0, cells = 0; ord[k++] = o[i]; if (only < 0) for (int j = 0; j < NLANG; j++) if (j != i && o[j].d) ord[k++] = o[j];
        char err[180]; size_t nn; uint8_t *r = tab_apply(o[i].d, o[i].n, ord, k, langs[i], only >= 0, table, t, n, &nn, &cells, err, sizeof err); any = !r || cells; free(r);
    }
    return any;
}
static void share_table(const char *rel, const char *t, const char *end, Str *out) {
    const char *b = strrchr(rel, '/'); int only = b ? lang_at(rel) : -1; char table[80]; snprintf(table, sizeof table, "%s", b ? b + 1 : rel); char *dot = strrchr(table, '.'); if (dot) *dot = 0;
    if (!_stricmp(table, "boss_moves") || !_stricmp(table, "enemy_moves")) { str_add(out, t, (size_t)(end - t)); return; }      /* (numbers of a few rows) */
    Blob o[NLANG]; for (int i = 0; i < NLANG; i++) { char p[64]; snprintf(p, sizeof p, "btl/bdat/%s/bdat.bin", langs[i]); int id = fs_lookup(p); o[i].n = 0; o[i].d = id < 0 ? NULL : rom_file((uint32_t)id, &o[i].n); }
    const char *head = NULL; size_t headn = 0; Str try = { 0 };
    for (const char *p = t, *e; p < end; p = e < end ? e + 1 : end) {
        if (!(e = memchr(p, '\n', (size_t)(end - p)))) e = end;
        size_t k = (size_t)(e - p); if (k && p[k - 1] == '\r') k--; if (!k) continue;
        if (!head) { head = p; headn = k; str_add(out, p, k); str_add(out, "\n", 1); continue; }
        try.n = 0; str_add(&try, head, headn); str_add(&try, "\n", 1); size_t at = try.n; str_add(&try, p, k); if (!try.d || !changes(o, only, table, try.d, try.n)) continue;
        const char *c = memchr(p, '\t', k); if (!c) { str_add(out, p, k); str_add(out, "\n", 1); continue; }
        try.n = at; str_add(&try, p, (size_t)(c - p)); int there = *p == '*' || !changes(o, only, table, try.d, try.n);      /* the bare row number changes nothing: not a new row */
        str_add(out, p, (size_t)(c - p));
        for (int tabs = 1; c < p + k; tabs++) {
            const char *x = c + 1, *y = memchr(x, '\t', (size_t)(p + k - x)); if (!y) y = p + k;
            int keep = y > x; if (keep && there && *p != '*') { try.n = at; str_add(&try, p, (size_t)((const char *)memchr(p, '\t', k) - p)); for (int q = 0; q < tabs; q++) str_add(&try, "\t", 1); str_add(&try, x, (size_t)(y - x)); keep = changes(o, only, table, try.d, try.n); }
            str_add(out, "\t", 1); if (keep) str_add(out, x, (size_t)(y - x)); c = y;
        }
        str_add(out, "\n", 1);
    }
    for (int i = 0; i < NLANG; i++) free((void *)o[i].d);
    free(try.d);
}
char *rt_mods_share_text(const char *rel, const char *text, size_t n) {
    Str s = { 0 }; if (!fs_read()) return NULL;
    str_add(&s, "", 0); if (n >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) text += 3, n -= 3;
    if (!_strnicmp(rel, "texts/", 6)) share_texts(rel + 6, text, text + n, &s); else if (!_strnicmp(rel, "tables/", 7)) share_table(rel + 7, text, text + n, &s); else str_add(&s, text, n);
    return s.d;
}
const uint8_t *rt_mods_rom_tables(void) { return rd32(rt_ram() + 0x3FFE40) == TAB_FNT && fs_read() ? rom_tab : NULL; }
uint32_t rt_mods_fingerprint(void) {             /* FNV-1a of the patched file table and every file's bytes (worked out once) */
    static int done; static uint32_t h;
    if (done) return h;
    done = 1; if (!nsorted) return h = 0;
    h = 2166136261u;
    for (uint32_t i = 0; i < fat_size; i++) h = (h ^ fat[i]) * 16777619u;
    for (int i = 0; i < nrepl; i++) for (uint32_t k = 0; k < repl[i].size; k++) h = (h ^ repl[i].data[k]) * 16777619u;
    if (nnewf) for (uint32_t i = 0; i < fnt2_size; i++) h = (h ^ fnt2[i]) * 16777619u;
    for (int i = 0; i < nnewf; i++) for (uint32_t k = 0; k < newf[i].r.size; k++) h = (h ^ newf[i].r.data[k]) * 16777619u;
    h = forms_hash(h);
    if (!h) h = 1;
    return h;
}

static void lay(uint64_t at, const uint8_t *d, uint32_t n, uint64_t a0, uint64_t a1, uint8_t *buf) {      /* the part of [at, at + n) that is in [a0, a1) */
    uint64_t s = a0 > at ? a0 : at, e = a1 < at + n ? a1 : at + n; if (s < e) memcpy(buf + (s - a0), d + (s - at), (size_t)(e - s));
}
void rt_mods_overlay(uint32_t addr, uint8_t *buf, uint32_t len) {
    uint64_t a0 = addr, a1 = (uint64_t)addr + len;
    if (a1 > TAB_FAT) { if (fs_read()) { lay(TAB_FAT, fat2, fat2_size, a0, a1, buf); lay(TAB_FNT, fnt2, fnt2_size, a0, a1, buf); } return; }
    if (!nsorted) return;
    lay(fat_off, fat, fat_size, a0, a1, buf);
    int a = 0, b = nsorted; while (a < b) { int m = (a + b) / 2; if ((uint64_t)sorted[m].addr + sorted[m].size <= a0) a = m + 1; else b = m; }      /* places never overlap: the first that ends behind a0 */
    for (; a < nsorted && sorted[a].addr < a1; a++) lay(sorted[a].addr, sorted[a].data, sorted[a].size, a0, a1, buf);
}

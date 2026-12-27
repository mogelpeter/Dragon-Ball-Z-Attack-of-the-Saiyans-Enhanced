//! dCHR: the game's sprite files (characters, enemies, field objects, menu icons). Layout (docs/ANALYSIS.md):
//! "dCHR", +4 version, +5 palette count n, +6 u16 tile count t, n palettes of 16 RGB555 colours, t 8x8 tiles of 4 bits per
//! pixel (low nibble = left pixel), then the animation data (kept as it is). As a picture: a sheet of the tiles in file order,
//! `COLS` tiles per row, with all palettes in the PNG's palette (entry p*16+c = colour c of palette p).

pub const COLS: usize = 16;

pub struct Chr {
    pub pals: Vec<[u16; 16]>,
    /// t tiles of 64 colour numbers (0..15), row by row
    pub tiles: Vec<[u8; 64]>,
}

pub fn is_chr(d: &[u8]) -> bool { d.len() >= 8 && &d[..4] == b"dCHR" }

pub fn decode(d: &[u8]) -> Result<Chr, String> {
    if !is_chr(d) { return Err("not a dCHR file".into()); }
    let n = d[5] as usize;
    let t = u16::from_le_bytes([d[6], d[7]]) as usize;
    if n == 0 || n > 16 { return Err(format!("{n} palettes (expected 1..16)")); }
    if 8 + 32 * n + 32 * t > d.len() { return Err("the file is shorter than its palettes and tiles".into()); }
    let pals = (0..n).map(|p| {
        let mut a = [0u16; 16];
        for (c, w) in a.iter_mut().enumerate() { let o = 8 + p * 32 + c * 2; *w = u16::from_le_bytes([d[o], d[o + 1]]); }
        a
    }).collect();
    let base = 8 + 32 * n;
    let tiles = (0..t).map(|i| {
        let mut px = [0u8; 64];
        for (k, &b) in d[base + i * 32..base + i * 32 + 32].iter().enumerate() { px[k * 2] = b & 15; px[k * 2 + 1] = b >> 4; }
        px
    }).collect();
    Ok(Chr { pals, tiles })
}

/// The original file with new palettes (same count) and tiles (more are possible); everything else is kept byte for byte.
pub fn encode(orig: &[u8], c: &Chr) -> Vec<u8> {
    let end = 8 + 32 * c.pals.len() + 32 * u16::from_le_bytes([orig[6], orig[7]]) as usize;
    let mut d = orig[..end].to_vec();
    d.resize(8 + 32 * c.pals.len() + 32 * c.tiles.len(), 0);
    d.extend_from_slice(&orig[end..]);
    d[6..8].copy_from_slice(&(c.tiles.len() as u16).to_le_bytes());
    for (p, pal) in c.pals.iter().enumerate() {
        for (i, w) in pal.iter().enumerate() { d[8 + p * 32 + i * 2..][..2].copy_from_slice(&w.to_le_bytes()); }
    }
    let base = 8 + 32 * c.pals.len();
    for (i, t) in c.tiles.iter().enumerate() {
        for k in 0..32 { d[base + i * 32 + k] = t[k * 2] | t[k * 2 + 1] << 4; }
    }
    d
}

/// Size of the sheet in pixels.
pub fn sheet_size(tiles: usize) -> (usize, usize) {
    let cols = tiles.clamp(1, COLS);
    (cols * 8, tiles.div_ceil(cols).max(1) * 8)
}

/// The tiles as a sheet of colour numbers p*16+c (p = the palette shown); cells after the last tile are 0.
pub fn to_sheet(c: &Chr, pal: usize) -> (usize, usize, Vec<u8>) {
    let (w, h) = sheet_size(c.tiles.len());
    let mut px = vec![0u8; w * h];
    let cols = w / 8;
    for (i, t) in c.tiles.iter().enumerate() {
        let (tx, ty) = (i % cols * 8, i / cols * 8);
        for y in 0..8 { for x in 0..8 { px[(ty + y) * w + tx + x] = (pal * 16) as u8 + t[y * 8 + x]; } }
    }
    (w, h, px)
}

/// Reads tile i of a sheet of colour numbers (0..15 each).
pub fn tile_of(w: usize, px: &[u8], i: usize) -> [u8; 64] {
    let cols = w / 8;
    let (tx, ty) = (i % cols * 8, i / cols * 8);
    let mut t = [0u8; 64];
    for y in 0..8 { for x in 0..8 { t[y * 8 + x] = px[(ty + y) * w + tx + x]; } }
    t
}

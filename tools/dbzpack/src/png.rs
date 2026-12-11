//! Minimal PNG reader / writer (no dependencies): reads 8-bit and palette PNGs (all colour types, bit depths 1..8 / 16,
//! not interlaced), writes 8-bit palette PNGs (zlib with fixed-Huffman LZ77).

pub struct Image {
    pub w: usize,
    pub h: usize,
    /// Some(palette RGBA) when the PNG is a palette image; then `px` are indices, else `px` are RGBA (4 bytes per pixel).
    pub palette: Option<Vec<[u8; 4]>>,
    pub px: Vec<u8>,
}

// ---------- CRC / Adler ----------
fn crc32(data: &[u8]) -> u32 {
    let mut c = 0xFFFF_FFFFu32;
    for &b in data {
        c ^= b as u32;
        for _ in 0..8 { c = if c & 1 != 0 { 0xEDB8_8320 ^ (c >> 1) } else { c >> 1 }; }
    }
    !c
}
fn adler32(data: &[u8]) -> u32 {
    let (mut a, mut b) = (1u32, 0u32);
    for chunk in data.chunks(5552) {
        for &x in chunk { a += x as u32; b += a; }
        a %= 65521; b %= 65521;
    }
    (b << 16) | a
}

// ---------- inflate ----------
struct Bits<'a> { d: &'a [u8], p: usize, bit: u32, n: u32 }
impl<'a> Bits<'a> {
    fn need(&mut self, k: u32) -> Result<u32, String> {
        while self.n < k {
            let b = *self.d.get(self.p).ok_or("PNG data ends too early")?;
            self.p += 1; self.bit |= (b as u32) << self.n; self.n += 8;
        }
        let v = self.bit & ((1u64 << k) - 1) as u32;
        self.bit >>= k; self.n -= k;
        Ok(v)
    }
}
struct Huff { count: [u16; 16], sym: Vec<u16> }
impl Huff {
    fn new(lens: &[u8]) -> Huff {
        let mut count = [0u16; 16];
        for &l in lens { count[l as usize] += 1; }
        count[0] = 0;
        let mut offs = [0u16; 16];
        for i in 1..16 { offs[i] = offs[i - 1] + count[i - 1]; }
        let mut sym = vec![0u16; lens.len()];
        for (s, &l) in lens.iter().enumerate() { if l != 0 { sym[offs[l as usize] as usize] = s as u16; offs[l as usize] += 1; } }
        Huff { count, sym }
    }
    fn decode(&self, b: &mut Bits) -> Result<u16, String> {
        let (mut code, mut first, mut index) = (0i32, 0i32, 0i32);
        for len in 1..16 {
            code |= b.need(1)? as i32;
            let count = self.count[len] as i32;
            if code - count < first { return Ok(self.sym[(index + (code - first)) as usize]); }
            index += count; first += count; first <<= 1; code <<= 1;
        }
        Err("bad Huffman code in PNG".into())
    }
}
const LBASE: [u16; 29] = [3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258];
const LEXT: [u8; 29] = [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0];
const DBASE: [u16; 30] = [1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577];
const DEXT: [u8; 30] = [0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13];

fn inflate(zlib: &[u8]) -> Result<Vec<u8>, String> {
    if zlib.len() < 2 || (zlib[0] & 15) != 8 { return Err("PNG: not a deflate stream".into()); }
    let mut b = Bits { d: &zlib[2..], p: 0, bit: 0, n: 0 };
    let mut out = Vec::new();
    loop {
        let last = b.need(1)?;
        match b.need(2)? {
            0 => {
                b.bit = 0; b.n = 0;
                let d = b.d;
                if b.p + 4 > d.len() { return Err("PNG data ends too early".into()); }
                let len = u16::from_le_bytes([d[b.p], d[b.p + 1]]) as usize;
                b.p += 4;
                out.extend_from_slice(d.get(b.p..b.p + len).ok_or("PNG data ends too early")?);
                b.p += len;
            }
            t @ (1 | 2) => {
                let (lit, dist) = if t == 1 {
                    let mut l = [8u8; 288];
                    l[144..256].fill(9); l[256..280].fill(7);
                    (Huff::new(&l), Huff::new(&[5u8; 30]))
                } else {
                    let hlit = b.need(5)? as usize + 257;
                    let hdist = b.need(5)? as usize + 1;
                    let hclen = b.need(4)? as usize + 4;
                    const ORD: [usize; 19] = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15];
                    let mut cl = [0u8; 19];
                    for &o in ORD.iter().take(hclen) { cl[o] = b.need(3)? as u8; }
                    let ch = Huff::new(&cl);
                    let mut lens = Vec::with_capacity(hlit + hdist);
                    while lens.len() < hlit + hdist {
                        let s = ch.decode(&mut b)?;
                        match s {
                            0..=15 => lens.push(s as u8),
                            16 => { let p = *lens.last().ok_or("bad PNG code lengths")?; for _ in 0..3 + b.need(2)? { lens.push(p); } }
                            17 => { for _ in 0..3 + b.need(3)? { lens.push(0); } }
                            _ => { for _ in 0..11 + b.need(7)? { lens.push(0); } }
                        }
                    }
                    if lens.len() > hlit + hdist { return Err("bad PNG code lengths".into()); }
                    (Huff::new(&lens[..hlit]), Huff::new(&lens[hlit..]))
                };
                loop {
                    let s = lit.decode(&mut b)? as usize;
                    if s < 256 { out.push(s as u8); continue; }
                    if s == 256 { break; }
                    let s = s - 257;
                    if s >= 29 { return Err("bad PNG length code".into()); }
                    let len = LBASE[s] as usize + b.need(LEXT[s] as u32)? as usize;
                    let ds = dist.decode(&mut b)? as usize;
                    if ds >= 30 { return Err("bad PNG distance code".into()); }
                    let d = DBASE[ds] as usize + b.need(DEXT[ds] as u32)? as usize;
                    if d > out.len() { return Err("bad PNG distance".into()); }
                    let start = out.len() - d;
                    for i in 0..len { let v = out[start + i]; out.push(v); }
                }
            }
            _ => return Err("bad PNG block type".into()),
        }
        if last == 1 { break; }
    }
    Ok(out)
}

// ---------- deflate (fixed Huffman, hash-chain LZ77) ----------
struct BitOut { v: Vec<u8>, bit: u32, n: u32 }
impl BitOut {
    fn put(&mut self, val: u32, k: u32) {
        self.bit |= val << self.n; self.n += k;
        while self.n >= 8 { self.v.push(self.bit as u8); self.bit >>= 8; self.n -= 8; }
    }
    fn code(&mut self, code: u32, len: u32) { // Huffman codes go most significant bit first
        let mut r = 0;
        for i in 0..len { r |= ((code >> i) & 1) << (len - 1 - i); }
        self.put(r, len);
    }
    fn lit(&mut self, s: u32) {
        match s {
            0..=143 => self.code(0x30 + s, 8),
            144..=255 => self.code(0x190 + s - 144, 9),
            256..=279 => self.code(s - 256, 7),
            _ => self.code(0xC0 + s - 280, 8),
        }
    }
}
fn deflate(data: &[u8]) -> Vec<u8> {
    let mut o = BitOut { v: vec![0x78, 0x01], bit: 0, n: 0 };
    o.put(1, 1); o.put(1, 2);
    const WIN: usize = 32768;
    let mut head = vec![usize::MAX; 1 << 15];
    let mut prev = vec![usize::MAX; data.len()];
    let hash = |i: usize| ((data[i] as usize) << 10 ^ (data[i + 1] as usize) << 5 ^ data[i + 2] as usize) & 0x7FFF;
    let mut i = 0;
    let insert = |i: usize, head: &mut Vec<usize>, prev: &mut Vec<usize>| {
        if i + 2 < data.len() { let h = hash(i); prev[i] = head[h]; head[h] = i; }
    };
    while i < data.len() {
        let (mut best, mut bd) = (0usize, 0usize);
        if i + 2 < data.len() {
            let mut c = head[hash(i)];
            let mut tries = 64;
            while c != usize::MAX && i - c <= WIN && tries > 0 {
                let max = (data.len() - i).min(258);
                let mut l = 0;
                while l < max && data[c + l] == data[i + l] { l += 1; }
                if l > best { best = l; bd = i - c; if l == max { break; } }
                c = prev[c]; tries -= 1;
            }
        }
        if best >= 3 {
            let s = LBASE.iter().rposition(|&b| b as usize <= best).unwrap();
            o.lit(257 + s as u32); o.put((best - LBASE[s] as usize) as u32, LEXT[s] as u32);
            let ds = DBASE.iter().rposition(|&b| b as usize <= bd).unwrap();
            o.code(ds as u32, 5); o.put((bd - DBASE[ds] as usize) as u32, DEXT[ds] as u32);
            for k in 0..best { insert(i + k, &mut head, &mut prev); }
            i += best;
        } else {
            o.lit(data[i] as u32); insert(i, &mut head, &mut prev); i += 1;
        }
    }
    o.lit(256);
    if o.n > 0 { o.v.push(o.bit as u8); }
    o.v.extend_from_slice(&adler32(data).to_be_bytes());
    o.v
}

// ---------- PNG ----------
fn chunk(out: &mut Vec<u8>, kind: &[u8; 4], data: &[u8]) {
    out.extend_from_slice(&(data.len() as u32).to_be_bytes());
    let start = out.len();
    out.extend_from_slice(kind); out.extend_from_slice(data);
    let c = crc32(&out[start..]);
    out.extend_from_slice(&c.to_be_bytes());
}

/// Writes an 8-bit palette PNG.
pub fn write_indexed(w: usize, h: usize, palette: &[[u8; 3]], px: &[u8]) -> Vec<u8> {
    let mut out = b"\x89PNG\r\n\x1a\n".to_vec();
    let mut ihdr = Vec::new();
    ihdr.extend_from_slice(&(w as u32).to_be_bytes()); ihdr.extend_from_slice(&(h as u32).to_be_bytes());
    ihdr.extend_from_slice(&[8, 3, 0, 0, 0]);
    chunk(&mut out, b"IHDR", &ihdr);
    chunk(&mut out, b"PLTE", &palette.concat());
    let mut raw = Vec::with_capacity((w + 1) * h);
    for y in 0..h { raw.push(0); raw.extend_from_slice(&px[y * w..y * w + w]); }
    chunk(&mut out, b"IDAT", &deflate(&raw));
    chunk(&mut out, b"IEND", &[]);
    out
}

pub fn read(d: &[u8]) -> Result<Image, String> {
    if d.len() < 8 || &d[..8] != b"\x89PNG\r\n\x1a\n" { return Err("not a PNG file".into()); }
    let mut p = 8;
    let (mut w, mut h, mut depth, mut ct, mut inter) = (0usize, 0usize, 0u8, 0u8, 0u8);
    let mut plte: Vec<[u8; 4]> = Vec::new();
    let mut trns: Vec<u8> = Vec::new();
    let mut idat = Vec::new();
    while p + 8 <= d.len() {
        let len = u32::from_be_bytes(d[p..p + 4].try_into().unwrap()) as usize;
        let kind = &d[p + 4..p + 8];
        let body = d.get(p + 8..p + 8 + len).ok_or("PNG chunk ends too early")?;
        match kind {
            b"IHDR" => {
                w = u32::from_be_bytes(body[0..4].try_into().unwrap()) as usize;
                h = u32::from_be_bytes(body[4..8].try_into().unwrap()) as usize;
                depth = body[8]; ct = body[9]; inter = body[12];
            }
            b"PLTE" => plte = body.chunks(3).map(|c| [c[0], c[1], c[2], 255]).collect(),
            b"tRNS" => trns = body.to_vec(),
            b"IDAT" => idat.extend_from_slice(body),
            b"IEND" => break,
            _ => {}
        }
        p += 12 + len;
    }
    if inter != 0 { return Err("interlaced PNGs are not supported: save it without interlacing".into()); }
    if w == 0 || h == 0 || w > 8192 || h > 8192 { return Err("PNG has a bad size".into()); }
    let chans = match ct { 0 => 1, 2 => 3, 3 => 1, 4 => 2, 6 => 4, _ => return Err("unknown PNG colour type".into()) };
    if !matches!(depth, 1 | 2 | 4 | 8 | 16) || (depth < 8 && !matches!(ct, 0 | 3)) || (depth == 16 && ct == 3) {
        return Err("unsupported PNG bit depth".into());
    }
    let bpp_bits = chans * depth as usize;
    let stride = (w * bpp_bits + 7) / 8;
    let bpp = ((bpp_bits + 7) / 8).max(1);
    let raw = inflate(&idat)?;
    if raw.len() < (stride + 1) * h { return Err("PNG image data is too short".into()); }
    let mut img = vec![0u8; stride * h];
    for y in 0..h {
        let f = raw[y * (stride + 1)];
        let src = &raw[y * (stride + 1) + 1..(y + 1) * (stride + 1)];
        for x in 0..stride {
            let a = if x >= bpp { img[y * stride + x - bpp] as i32 } else { 0 };
            let b = if y > 0 { img[(y - 1) * stride + x] as i32 } else { 0 };
            let c = if x >= bpp && y > 0 { img[(y - 1) * stride + x - bpp] as i32 } else { 0 };
            let v = match f {
                0 => 0, 1 => a, 2 => b, 3 => (a + b) / 2,
                4 => { let pp = a + b - c; let (pa, pb, pc) = ((pp - a).abs(), (pp - b).abs(), (pp - c).abs());
                       if pa <= pb && pa <= pc { a } else if pb <= pc { b } else { c } }
                _ => return Err("bad PNG filter".into()),
            };
            img[y * stride + x] = (src[x] as i32 + v) as u8;
        }
    }
    // sample n (0-based) of row y, scaled to 8 bits
    let sample = |y: usize, n: usize| -> u8 {
        let row = &img[y * stride..];
        match depth {
            16 => row[n * 2],
            8 => row[n],
            _ => {
                let bit = n * depth as usize;
                let v = (row[bit / 8] >> (8 - depth as usize - bit % 8)) & ((1u8 << depth) - 1);
                if ct == 3 { v } else { (v as u32 * 255 / ((1u32 << depth) - 1)) as u8 }
            }
        }
    };
    if ct == 3 {
        for (i, &a) in trns.iter().enumerate() { if let Some(e) = plte.get_mut(i) { e[3] = a; } }
        let mut px = Vec::with_capacity(w * h);
        for y in 0..h { for x in 0..w { px.push(sample(y, x)); } }
        return Ok(Image { w, h, palette: Some(plte), px });
    }
    let key: Option<Vec<u8>> = if trns.is_empty() { None } else {
        Some(trns.chunks(2).map(|c| if depth == 16 { c[0] } else { c[1] }).collect())
    };
    let mut px = Vec::with_capacity(w * h * 4);
    for y in 0..h {
        for x in 0..w {
            let s = |k: usize| sample(y, x * chans + k);
            let rgba = match ct {
                0 => { let g = s(0); [g, g, g, if key.as_deref() == Some(&[g][..]) { 0 } else { 255 }] }
                2 => { let c = [s(0), s(1), s(2)]; [c[0], c[1], c[2], if key.as_deref() == Some(&c[..]) { 0 } else { 255 }] }
                4 => { let g = s(0); [g, g, g, s(1)] }
                _ => [s(0), s(1), s(2), s(3)],
            };
            px.extend_from_slice(&rgba);
        }
    }
    Ok(Image { w, h, palette: None, px })
}

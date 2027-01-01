//! The animations of a sprite file (dCHR version 2), behind its tiles: u16 count, u16 0, u16 place of every animation (from the first of these
//! words on), then the animations. An animation is a row of frames up to a 0 byte. A frame: number of parts, how long it is shown, its
//! parts of 4 bytes, number of marks, marks of 3 bytes, filled up to an even length. A frame that needs bigger numbers starts with 16, has 2 bytes
//! for the time and parts of 6 bytes. The first part is the front one. As text: docs/MODS.md, "Sprites".
//! That the data is built like this is known from the Tinke plugin "DB KAI RPG" (GPL-3); this is a reader and writer of its own.
use crate::chr::Chr;

#[derive(Clone, Debug, PartialEq)]
pub struct Part { pub x: i32, pub y: i32, pub tile: u32, pub size: usize, pub flip_x: bool, pub flip_y: bool, pub glass: bool }
#[derive(Clone, Debug, PartialEq)]
pub struct Frame { pub wide: bool, pub time: u32, pub parts: Vec<Part>, pub marks: Vec<[u8; 3]> }
pub type Anims = Vec<Vec<Frame>>;

/// width and height by shape * 4 + size, as the DS has them
const SIZES: [(usize, usize); 12] = [(8, 8), (16, 16), (32, 32), (64, 64), (16, 8), (32, 8), (32, 16), (64, 32), (8, 16), (8, 32), (16, 32), (32, 64)];

pub fn start(d: &[u8]) -> usize { 8 + 32 * d[5] as usize + 32 * u16::from_le_bytes([d[6], d[7]]) as usize }

pub fn read(d: &[u8]) -> Result<Anims, String> {
    let bad = || "the animation data is damaged".to_string();
    let b = d.get(start(d)..).filter(|b| b.len() >= 4 && d[4] == 2).ok_or("this sprite file has no animations")?;
    let u8at = |p: usize| b.get(p).copied().ok_or_else(bad); let u16at = |p: usize| Ok::<u32, String>(u8at(p)? as u32 | (u8at(p + 1)? as u32) << 8);
    (0..u16at(0)? as usize).map(|i| {
        let mut p = 4 + u16at(4 + 2 * i)? as usize; let mut frames = vec![];
        loop {
            let mut k = u8at(p)?; if k == 0 { return Ok(frames); } p += 1; let wide = k == 16;
            let time = if wide { let t = u16at(p)?; k = u8at(p + 2)?; p += 3; t } else { p += 1; u8at(p - 1)? as u32 };
            let mut parts = vec![];
            for _ in 0..k {
                let q = if wide {
                    let (a, c, tile) = (u16at(p)?, u16at(p + 2)?, u16at(p + 4)?); p += 6;
                    Part { x: ((c & 0xFFF) as i32) << 20 >> 20, y: ((a & 0x3FF) as i32) << 22 >> 22, tile, size: (a >> 14 << 2 | c >> 14) as usize, flip_x: c & 0x1000 != 0, flip_y: c & 0x2000 != 0, glass: a & 0x400 != 0 }
                } else {
                    let f = u8at(p + 3)? as u32; p += 4;
                    Part { x: b[p - 4] as i8 as i32, y: b[p - 3] as i8 as i32, tile: b[p - 2] as u32 | (f & 1) << 8, size: (f & 12 | f >> 6) as usize, flip_x: f & 16 != 0, flip_y: f & 32 != 0, glass: f & 2 != 0 }
                };
                if q.size > 11 { return Err(bad()); } parts.push(q);
            }
            let m = u8at(p)? as usize; let marks = b.get(p + 1..p + 1 + 3 * m).ok_or_else(bad)?.chunks(3).map(|c| [c[0], c[1], c[2]]).collect(); p += 1 + 3 * m; p += p & 1;
            frames.push(Frame { wide, time, parts, marks });
        }
    }).collect()
}

/// The sprite file with these animations; everything before them stays.
pub fn write(d: &[u8], a: &Anims) -> Result<Vec<u8>, String> {
    let mut o = vec![0u8; 4 + 2 * a.len()]; o[..2].copy_from_slice(&(a.len() as u16).to_le_bytes());
    for (i, frames) in a.iter().enumerate() {
        let at = u16::try_from(o.len() - 4).map_err(|_| "too many frames: the animations of a sprite must stay below 64 KB")?; o[4 + 2 * i..6 + 2 * i].copy_from_slice(&at.to_le_bytes());
        for f in frames {
            let wide = f.wide;
            if wide { o.push(16); o.extend((f.time as u16).to_le_bytes()); o.push(f.parts.len() as u8); } else { o.extend([f.parts.len() as u8, f.time as u8]); }
            for p in &f.parts {
                let (shape, size, fx, fy) = (p.size as u32 >> 2, p.size as u32 & 3, p.flip_x as u32, p.flip_y as u32);
                if wide { for w in [p.y as u32 & 0x3FF | (p.glass as u32) << 10 | shape << 14, p.x as u32 & 0xFFF | fx << 12 | fy << 13 | size << 14, p.tile] { o.extend((w as u16).to_le_bytes()); } }
                else { o.extend([p.x as u8, p.y as u8, p.tile as u8, (p.tile >> 8 | (p.glass as u32) << 1 | shape << 2 | fx << 4 | fy << 5 | size << 6) as u8]); }
            }
            o.push(f.marks.len() as u8); o.extend(f.marks.concat()); if o.len() % 2 == 1 { o.push(0); }
        }
        o.extend([0, 0]);
    }
    Ok([&d[..start(d)], &o].concat())
}

pub fn mark(m: &[u8; 3]) -> (u8, i32, i32) { (m[0] & 15, if m[0] & 0x20 != 0 { -(m[1] as i32) } else { m[1] as i32 }, if m[0] & 0x80 != 0 { -(m[2] as i32) } else { m[2] as i32 }) }
fn mark_of(id: u8, x: i32, y: i32) -> [u8; 3] { [id | (x < 0) as u8 * 0x20 | (y < 0) as u8 * 0x80, x.unsigned_abs() as u8, y.unsigned_abs() as u8] }

pub fn to_text(a: &Anims) -> String {
    let mut o = String::from("# The animations of a sprite. [number]; frame <how long it is shown>; then its parts, the front one first:\n#   <width>x<height> tile <first tile> at <x> <y> [flip-x] [flip-y] [glass]        (0 0 is where the figure stands)\n#   mark <number> at <x> <y>        a place the game looks up, such as where an effect starts\n");
    for (i, frames) in a.iter().enumerate() {
        o += &format!("\n[{i}]\n");
        for f in frames {
            o += &format!("frame {}{}\n", f.time, if f.wide { " wide" } else { "" });
            for p in &f.parts { let (w, h) = SIZES[p.size]; o += &format!("    {w}x{h} tile {} at {} {}{}{}{}\n", p.tile, p.x, p.y, if p.flip_x { " flip-x" } else { "" }, if p.flip_y { " flip-y" } else { "" }, if p.glass { " glass" } else { "" }); }
            for m in &f.marks { let (id, x, y) = mark(m); o += &format!("    mark {id} at {x} {y}{}\n", if mark_of(id, x, y) != *m { format!(" raw {}", m[0]) } else { String::new() }); }
        }
    }
    o
}

pub fn from_text(t: &str, tiles: usize) -> Result<Anims, String> {
    let mut a: Anims = vec![];
    for (no, l) in t.trim_start_matches('\u{feff}').lines().enumerate() {
        let l = l.split('#').next().unwrap().trim(); if l.is_empty() { continue; }
        let err = |m: String| format!("line {}: {m}", no + 1); let w: Vec<&str> = l.split_whitespace().collect();
        let int = |i: usize, lo: i32, hi: i32| -> Result<i32, String> { let v = w.get(i).and_then(|v| v.parse::<i32>().ok()).ok_or_else(|| err(format!("a number is missing in: {l}")))?; if v < lo || v > hi { Err(err(format!("{v} is outside {lo}..{hi}"))) } else { Ok(v) } };
        if let Some(n) = l.strip_prefix('[') {
            if n.trim_end_matches(']').trim().parse() != Ok(a.len()) { return Err(err(format!("[{}] expected: the animations are numbered one after the other", a.len()))); } a.push(vec![]); continue;
        }
        let frames = a.last_mut().ok_or_else(|| err("[0] must come first".into()))?;
        if w[0] == "frame" { frames.push(Frame { wide: w.get(2) == Some(&"wide"), time: int(1, 0, 65535)? as u32, parts: vec![], marks: vec![] }); continue; }
        let f = frames.last_mut().ok_or_else(|| err("a frame must come first".into()))?;
        if w[0] == "mark" && w.get(2) == Some(&"at") {
            let mut m = mark_of(int(1, 0, 15)? as u8, int(3, -255, 255)?, int(4, -255, 255)?); if w.get(5) == Some(&"raw") { m[0] = int(6, 0, 255)? as u8; }
            f.marks.push(m); if f.marks.len() > 255 { return Err(err("more than 255 marks".into())); } continue;
        }
        let size = SIZES.iter().position(|s| w[0] == format!("{}x{}", s.0, s.1)).ok_or_else(|| err(format!("frame, mark or a size expected ({}), not {}", SIZES.map(|s| format!("{}x{}", s.0, s.1)).join(", "), w[0])))?;
        if w.get(1) != Some(&"tile") || w.get(3) != Some(&"at") { return Err(err(format!("<size> tile <number> at <x> <y> expected: {l}"))); }
        let mut p = Part { x: int(4, -2048, 2047)?, y: int(5, -512, 511)?, tile: int(2, 0, 65535)? as u32, size, flip_x: false, flip_y: false, glass: false };
        for k in &w[6..] { match *k { "flip-x" => p.flip_x = true, "flip-y" => p.flip_y = true, "glass" => p.glass = true, _ => return Err(err(format!("flip-x, flip-y or glass expected, not {k}"))) } }
        if p.tile as usize + SIZES[size].0 * SIZES[size].1 / 64 > tiles { return Err(err(format!("this part needs tiles up to {}, the file has {tiles}", p.tile as usize + SIZES[size].0 * SIZES[size].1 / 64 - 1))); }
        f.parts.push(p); if f.parts.len() > 127 { return Err(err("more than 127 parts in a frame".into())); }
    }
    // big numbers need the wide form, and so does a frame without parts (its 0 would end the animation)
    for f in a.iter_mut().flatten() { f.wide |= f.time > 255 || f.parts.is_empty() || f.parts.len() >= 16 || f.parts.iter().any(|p| p.tile > 511 || i8::try_from(p.x).is_err() || i8::try_from(p.y).is_err()); }
    Ok(a)
}

/// One animation as a picture: its frames side by side (width, height, colour numbers), or None without a visible part.
pub fn draw(c: &Chr, frames: &[Frame], pal: usize) -> Option<(usize, usize, Vec<u8>)> {
    let all = || frames.iter().flat_map(|f| &f.parts); let (x0, y0) = (all().map(|p| p.x).min()?, all().map(|p| p.y).min()?);
    let (x1, y1) = (all().map(|p| p.x + SIZES[p.size].0 as i32).max()?, all().map(|p| p.y + SIZES[p.size].1 as i32).max()?); let (w, h) = ((x1 - x0) as usize, (y1 - y0) as usize);
    let full = w * frames.len(); if full * h > 1 << 26 { return None; } let mut px = vec![(pal * 16) as u8; full * h];
    for (i, f) in frames.iter().enumerate() { for p in f.parts.iter().rev() {
        let (pw, ph) = SIZES[p.size];
        for y in 0..ph { for x in 0..pw {
            let (sx, sy) = (if p.flip_x { pw - 1 - x } else { x }, if p.flip_y { ph - 1 - y } else { y });
            let v = c.tiles.get(p.tile as usize + sy / 8 * (pw / 8) + sx / 8).map_or(0, |t| t[sy % 8 * 8 + sx % 8]);
            if v != 0 { px[((p.y - y0) as usize + y) * full + i * w + (p.x - x0) as usize + x] = (pal * 16) as u8 + v; }
        } }
    } }
    Some((full, h, px))
}

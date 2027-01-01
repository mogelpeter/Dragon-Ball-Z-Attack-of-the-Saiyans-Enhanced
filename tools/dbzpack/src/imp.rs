//! The game's picture formats (see docs/ANALYSIS.md): dIMG (raw), dIMP and dMAP (packed 8bpp stream, decoder at ARM9 0x0200A6C0).
//! The packed stream's offset table is built from small tables in the player's own arm9.bin (found by their contents, so EU and
//! USA both work); nothing of the game is stored here.

/// Offset table of the packed stream for a picture `width` pixels wide.
pub fn offsets(arm9: &[u8], width: usize) -> Result<Vec<i32>, String> {
    // the first table is -1..-16, -18..-48 step 2 (32 signed bytes); t1 (32), t2 (8), 2 bytes, then the 14-entry swap list follow
    let fixed: Vec<u8> = (1..=16).map(|i: i32| (-i) as u8).chain((9..=24).map(|i: i32| (-2 * i) as u8)).collect();
    let at = arm9.windows(32).position(|w| w == &fixed[..]).ok_or("arm9.bin: the picture decoder's tables were not found")?;
    let g = |o: usize, n: usize| arm9.get(at + o..at + o + n).ok_or("arm9.bin is cut short");
    let (t1, t2, perm) = (g(32, 32)?, g(64, 8)?, g(74, 14)?);
    let mut t: Vec<i32> = fixed.iter().map(|&b| b as i8 as i32).collect();
    for i in 32..256 { t.push(t2[i >> 5] as i8 as i32 * width as i32 + t1[i & 31] as i8 as i32); }
    for (i, &p) in perm.iter().enumerate() { t.swap(i + 2, p as usize); }
    Ok(t)
}

/// Decodes `total` pixels; returns them and the number of stream bytes used.
pub fn unpack(t: &[i32], src: &[u8], total: usize) -> Result<(Vec<u8>, usize), String> {
    let bad = || "packed picture data is damaged".to_string();
    let mut out = vec![*src.first().ok_or_else(bad)?];
    let mut p = 1;
    let byte = |p: usize| src.get(p).copied().ok_or_else(bad);
    while out.len() < total {
        let c = byte(p)? as usize; p += 1;
        if c < 0x10 {
            out.extend_from_slice(src.get(p..p + c + 1).ok_or_else(bad)?); p += c + 1;
        } else if c == 0x10 {
            let n = byte(p)? as usize + 3; p += 1;
            let v = *out.last().unwrap();
            out.extend(std::iter::repeat(v).take(n));
        } else if c < 0x20 {
        } else {
            let (off, n, lit) = if c < 0x80 { (t[c & 15], (c >> 4) + 1, 0) } else {
                let o = t[byte(p)? as usize]; p += 1; (o, (c & 15) + 3, (c >> 4) & 7)
            };
            for _ in 0..n {
                let s = out.len() as i64 + off as i64;
                if s < 0 || s as usize >= out.len() { return Err(bad()); }
                out.push(out[s as usize]);
            }
            out.extend_from_slice(src.get(p..p + lit).ok_or_else(bad)?); p += lit;
        }
    }
    out.truncate(total);
    Ok((out, p))
}

enum Tok { Lit(u8), Copy(usize, usize), Rle(usize) }

/// Packs pixels into the stream `unpack` reads (greedy: longest copy from any table offset, runs of one byte, literals).
pub fn pack(t: &[i32], px: &[u8]) -> Vec<u8> {
    let mut toks = Vec::new();
    let mut i = 1;
    let n = px.len();
    while i < n {
        // run of the previous byte
        let mut run = 0;
        while i + run < n && run < 258 && px[i + run] == px[i - 1] { run += 1; }
        let (mut best, mut bi) = (0usize, 0usize);
        for (k, &off) in t.iter().enumerate() {
            if off >= 0 || (i as i64 + off as i64) < 0 { continue; }
            let s = (i as i64 + off as i64) as usize;
            let max = (n - i).min(18);
            let mut l = 0;
            // byte by byte like the decoder, so a copy may overlap what it writes
            while l < max && px[s + l] == px[i + l] { l += 1; }
            if l > best || (l == best && l > 0 && k < 16 && bi >= 16) { best = l; bi = k; }
        }
        if run >= 3 && run > best { toks.push(Tok::Rle(run)); i += run; }
        else if best >= 3 { toks.push(Tok::Copy(bi, best)); i += best; }
        else { toks.push(Tok::Lit(px[i])); i += 1; }
    }
    let mut out = vec![px[0]];
    let mut j = 0;
    let lits = |j: usize, toks: &[Tok]| toks[j..].iter().take_while(|t| matches!(t, Tok::Lit(_))).count();
    while j < toks.len() {
        match toks[j] {
            Tok::Rle(r) => { out.push(0x10); out.push((r - 3) as u8); j += 1; }
            Tok::Copy(k, l) => {
                let after = lits(j + 1, &toks).min(7);
                if k < 16 && l <= 8 && after == 0 { out.push(((l - 1) << 4 | k) as u8); }
                else {
                    out.push((0x80 | after << 4 | (l - 3)) as u8); out.push(k as u8);
                    for t in &toks[j + 1..j + 1 + after] { if let Tok::Lit(b) = t { out.push(*b); } }
                    j += after;
                }
                j += 1;
            }
            Tok::Lit(_) => {
                let m = lits(j, &toks).min(16);
                out.push((m - 1) as u8);
                for t in &toks[j..j + m] { if let Tok::Lit(b) = t { out.push(*b); } }
                j += m;
            }
        }
    }
    out
}

/// A decoded picture: palette (RGB555 words as stored) and 8-bit indices.
pub struct Pic { pub kind: &'static str, pub w: usize, pub h: usize, pub pal: Vec<u16>, pub px: Vec<u8> }

fn u32le(d: &[u8], o: usize) -> Result<usize, String> {
    Ok(u32::from_le_bytes(d.get(o..o + 4).ok_or("file is cut short")?.try_into().unwrap()) as usize)
}
fn words(d: &[u8], o: usize, n: usize) -> Result<Vec<u16>, String> {
    let b = d.get(o..o + 2 * n).ok_or("file is cut short")?;
    Ok(b.chunks(2).map(|c| u16::from_le_bytes([c[0], c[1]])).collect())
}
/// dIMP palette sizes by header byte 5 (the table at ARM9 0x02092D7C)
const IMP_PAL: [usize; 8] = [256, 32, 4, 16, 256, 0, 8, 0];

pub fn decode(arm9: Option<&[u8]>, d: &[u8]) -> Result<Pic, String> {
    if d.len() < 16 { return Err("not a picture of the game (too short)".into()); }
    let need = || arm9.ok_or("arm9.bin is needed for dIMP / dMAP pictures (give it with --arm9)".to_string());
    match &d[..4] {
        b"dIMG" => {
            let (mode, w, h) = (d[5], d[6] as usize, d[7] as usize);
            match mode {
                0 => { let (w, h) = (w * 2, h * 2);
                       Ok(Pic { kind: "dIMG", w, h, pal: words(d, 8, 256)?, px: d.get(520..520 + w * h).ok_or("file is cut short")?.to_vec() }) }
                3 => { let (w, h) = (w * 4, h * 2);
                       let raw = d.get(40..40 + w * h / 2).ok_or("file is cut short")?;
                       let px = raw.iter().flat_map(|&b| [b & 15, b >> 4]).collect();
                       Ok(Pic { kind: "dIMG", w, h, pal: words(d, 8, 16)?, px }) }
                _ => Err(format!("dIMG mode {mode} is not known")),
            }
        }
        b"dIMP" => {
            let k = if d[4] == 0 { 2 } else { 8 };
            let (w, h) = (d[6] as usize * k, d[7] as usize * k);
            let n = IMP_PAL[d[5] as usize & 7];
            let t = offsets(need()?, w)?;
            let (px, _) = unpack(&t, d.get(8 + 2 * n..).ok_or("file is cut short")?, w * h)?;
            Ok(Pic { kind: "dIMP", w, h, pal: words(d, 8, n)?, px })
        }
        b"dMAP" => {
            let (w, h) = (d[6] as usize * 8, d[7] as usize * 8);
            let s = 16 + u32le(d, 12)?;
            let t = offsets(need()?, w)?;
            let (px, _) = unpack(&t, d.get(s + 512..).ok_or("file is cut short")?, w * h)?;
            Ok(Pic { kind: "dMAP", w, h, pal: words(d, s, 256)?, px })
        }
        _ => Err("not a picture of the game (no dIMG / dIMP / dMAP header)".into()),
    }
}

/// Builds a new file from the original `d` with a new palette and pixels (same size; everything else of the file kept).
pub fn encode(arm9: Option<&[u8]>, d: &[u8], pal: &[u16], px: &[u8]) -> Result<Vec<u8>, String> {
    let old = decode(arm9, d)?;
    assert!(pal.len() == old.pal.len() && px.len() == old.px.len());
    let palb: Vec<u8> = pal.iter().flat_map(|w| w.to_le_bytes()).collect();
    let mut o = d[..8].to_vec();
    match old.kind {
        "dIMG" if d[5] == 0 => { o.extend_from_slice(&palb); o.extend_from_slice(px); o.extend_from_slice(&d[520 + px.len()..]); }
        "dIMG" => {
            o.extend_from_slice(&palb);
            o.extend(px.chunks(2).map(|c| c[0] & 15 | (c[1] & 15) << 4));
            o.extend_from_slice(&d[40 + px.len() / 2..]);
        }
        "dIMP" => {
            o.extend_from_slice(&palb);
            o.extend_from_slice(&pack(&offsets(arm9.unwrap(), old.w)?, px));
        }
        _ => {
            // dMAP: header, extra header, palette, stream padded to 2 bytes, then the data after the picture (from the old end offset)
            let s = 16 + u32le(d, 12)?;
            let end = u32le(d, 8)?;
            o.extend_from_slice(&d[8..s]);
            o.extend_from_slice(&palb);
            o.extend_from_slice(&pack(&offsets(arm9.unwrap(), old.w)?, px));
            if o.len() % 2 == 1 { o.push(0); }
            let new_end = o.len() as u32;
            o[8..12].copy_from_slice(&new_end.to_le_bytes());
            o.extend_from_slice(d.get(end..).ok_or("dMAP end offset is past the file")?);
        }
    }
    Ok(o)
}

/// The second picture of a field map, behind the first one and as big: what the ground is like. Every 2 x 2 pixels are one place; the low halves of
/// its four bytes hold where one can walk (top right), what hurts (top left), shadow and visible steps (bottom right) and the area of the
/// enemies (bottom left), one bit per height where it matters (8 = the lowest). The high half of a byte says what lies before a figure:
/// 128 before one on the lowest height only ... 16 before all. Battle backgrounds have none.
pub fn ground(arm9: Option<&[u8]>, d: &[u8]) -> Result<Vec<u8>, String> {
    let p = decode(arm9, d)?;
    if p.kind != "dMAP" { return Err("not a map".into()); }
    let end = u32le(d, 8)?;
    let t = offsets(arm9.ok_or("arm9.bin is needed")?, p.w)?;
    let (px, n) = unpack(&t, d.get(end..).filter(|b| !b.is_empty()).ok_or("this map has no ground")?, p.w * p.h)?;
    if px.len() != p.w * p.h || d.len() - end > n + 3 { return Err("this map has no ground".into()); }
    Ok(px)
}
pub fn set_ground(arm9: Option<&[u8]>, d: &[u8], px: &[u8]) -> Result<Vec<u8>, String> {
    let old = ground(arm9, d)?;
    if px.len() != old.len() { return Err("the ground has another size than the map".into()); }
    if px == old { return Ok(d.to_vec()); }
    let w = d[6] as usize * 8;
    let mut o = d[..u32le(d, 8)?].to_vec();
    o.extend_from_slice(&pack(&offsets(arm9.ok_or("arm9.bin is needed")?, w)?, px));
    if o.len() % 2 == 1 { o.push(0); }
    if ground(arm9, &o)? != px { return Err("internal error: the ground does not read back the same".into()); }
    Ok(o)
}

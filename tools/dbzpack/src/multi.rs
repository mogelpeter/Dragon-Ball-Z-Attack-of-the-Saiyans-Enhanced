//! Files that hold several pictures. `.ima` (dIMP pictures) and `.a` (dCHR sprites): the end of every entry as u32 (the first word is the
//! size of this list without its last word), entries start at multiples of 64 bytes. `.bst` (faces of the dialogue): "dBST", u16 count, then u16 number,
//! u16 place / 512, u16 size / 512 per picture; a picture: i8 x, i8 y, u8 width, u8 height, u16 colours, the colours from 1 on, the packed pixels.
//! That .bst is built like this is known from the Tinke plugin "DB KAI RPG" (GPL-3); this is a reader and writer of its own.
use crate::imp::{offsets, pack, unpack, Pic};

fn r16(d: &[u8], o: usize) -> Result<usize, String> { Ok(u16::from_le_bytes(d.get(o..o + 2).ok_or("file is cut short")?.try_into().unwrap()) as usize) }
fn r32(d: &[u8], o: usize) -> Result<usize, String> { Ok(u32::from_le_bytes(d.get(o..o + 4).ok_or("file is cut short")?.try_into().unwrap()) as usize) }
fn up(v: usize, n: usize) -> usize { v.div_ceil(n) * n }

pub fn is_bst(d: &[u8]) -> bool { d.starts_with(b"dBST") }
/// (name, bytes) of every entry, or None when the file is not one of these
pub fn split(d: &[u8]) -> Option<Vec<(String, Vec<u8>)>> {
    if is_bst(d) {
        return (0..r16(d, 4).ok()?).map(|i| { let e = |k: usize| r16(d, 6 + 6 * i + 2 * k).ok(); let (at, n) = (e(1)? * 512, e(2)? * 512); Some((format!("{:04x}", e(0)?), d.get(at..at + n)?.to_vec())) }).collect();
    }
    let first = r32(d, 0).ok()?; if first == 0 || first % 4 != 0 || first > 1024 || d.len() < first + 4 { return None; } let base = up(first, 64); let mut from = 0;
    (0..first / 4).map(|i| { let end = r32(d, 4 * i + 4).ok()?; let e = d.get(base + from..base + end)?; from = up(end, 64); (e.starts_with(b"dIMP") || e.starts_with(b"dCHR")).then(|| (format!("{i:02}"), e.to_vec())) }).collect()
}
pub fn join(d: &[u8], entries: &[Vec<u8>]) -> Result<Vec<u8>, String> {
    let mut o;
    if is_bst(d) {
        o = d[..6 + 6 * entries.len()].to_vec();
        for (i, e) in entries.iter().enumerate() {
            o.resize(up(o.len(), 512), 0); let (at, n) = (o.len() / 512, e.len().div_ceil(512)); if at + n > 0xFFFF { return Err("the file gets too big".into()); }
            o[8 + 6 * i..10 + 6 * i].copy_from_slice(&(at as u16).to_le_bytes()); o[10 + 6 * i..12 + 6 * i].copy_from_slice(&(n as u16).to_le_bytes()); o.extend(e);
        }
        o.resize(up(o.len(), 512), 0);
    } else {
        let first = 4 * entries.len(); let base = up(first, 64); o = d[..base].to_vec();
        for (i, e) in entries.iter().enumerate() { o.resize(up(o.len(), 64), 0); o.extend(e); let end = (o.len() - base) as u32; o[4 * i + 4..4 * i + 8].copy_from_slice(&end.to_le_bytes()); }
        o.resize(up(o.len(), 64), 0);
    }
    Ok(o)
}

/// a picture of a .bst; colour 0 is see-through and has no colour in the file
pub fn face(arm9: Option<&[u8]>, e: &[u8]) -> Result<Pic, String> {
    let (w, h, n) = (*e.get(2).ok_or("file is cut short")? as usize, *e.get(3).ok_or("file is cut short")? as usize, r16(e, 4)?); if w == 0 || h == 0 || n == 0 || n > 256 { return Err("not a face picture".into()); }
    let mut pal = vec![0u16]; for i in 1..n { pal.push(r16(e, 4 + 2 * i)? as u16); }
    let t = offsets(arm9.ok_or("arm9.bin is needed for these pictures (give it with --arm9)")?, w)?; let (px, _) = unpack(&t, e.get(4 + 2 * n..).ok_or("file is cut short")?, w * h)?;
    Ok(Pic { kind: "dBST", w, h, pal, px })
}
pub fn new_face(arm9: Option<&[u8]>, e: &[u8], pal: &[u16], px: &[u8]) -> Result<Vec<u8>, String> {
    let mut o = e[..6].to_vec(); o.extend(pal[1..].iter().flat_map(|w| w.to_le_bytes())); o.extend(pack(&offsets(arm9.ok_or("arm9.bin is needed")?, e[2] as usize)?, px)); Ok(o)
}

//! data/<path>.diff of a shared mod: only the changes to a file of the game (src/core/moddiff.h says what is in it).
type Res<T> = Result<T, String>;

fn g32(d: &[u8], p: usize) -> Res<usize> { d.get(p..p + 4).map(|b| u32::from_le_bytes(b.try_into().unwrap()) as usize).ok_or("the .diff is damaged".into()) }
fn fnv(d: &[u8]) -> usize { d.iter().fold(0x811C_9DC5u32, |h, &b| (h ^ b as u32).wrapping_mul(0x0100_0193)) as usize }
/// the path of the game's file the changes are for
pub fn base(d: &[u8]) -> Res<&str> {
    let n = if d.starts_with(b"dDIF\x01") { *d.get(5).unwrap_or(&0) as usize } else { 0 };
    d.get(24..24 + n).filter(|b| !b.is_empty()).and_then(|b| std::str::from_utf8(b).ok()).ok_or("this is not a .diff of a mod".into())
}
pub fn apply(d: &[u8], old: &[u8]) -> Res<Vec<u8>> {
    let bad = || "the .diff is damaged".to_string(); let mut p = 24 + base(d)?.len(); let want = g32(d, 16)?;
    if g32(d, 8)? != old.len() || g32(d, 12)? != fnv(old) { return Err("this change was made for the other release of the game".into()); }
    if want > 0x200_0000 { return Err(bad()); }
    let mut r = Vec::with_capacity(want);
    while r.len() < want {
        let w = g32(d, p)?; p += 4; let n = w & 0x7FFF_FFFF; if n == 0 || n > want - r.len() { return Err(bad()); }
        if w >> 31 == 1 { let at = g32(d, p)?; p += 4; r.extend_from_slice(old.get(at..at + n).ok_or_else(bad)?); } else { r.extend_from_slice(d.get(p..p + n).ok_or_else(bad)?); p += n; }
    }
    if p != d.len() || fnv(&r) != g32(d, 20)? { return Err(bad()); }
    Ok(r)
}

//! Texts of the game's scripts (`.sb`): the string table is section 2 of the file (header: `SB  `, u16 version, u16 ?, then six
//! u32 section offsets at +8). The table is `u32 ?` (8), `u32 count`, `u32 offsets[count]` (from the end of the list), then the
//! strings, each ended by 0. Scripts name strings by their number, so a changed table keeps every number.
//! Game text is Windows-1252 (é, œ, ’, …), with tags such as `<p>` (new box), `<n>` (new line), `<k>` (wait for a key).

const CP1252: [u16; 32] = [
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178,
];

fn u32at(d: &[u8], o: usize) -> Result<usize, String> {
    Ok(u32::from_le_bytes(d.get(o..o + 4).ok_or("script is cut short")?.try_into().unwrap()) as usize)
}

pub struct Table { pub at: usize, pub tag: u32, pub strings: Vec<Vec<u8>> }

pub fn read(d: &[u8]) -> Result<Table, String> {
    if d.len() < 0x40 || &d[..4] != b"SB  " { return Err("not a script of the game (no SB header)".into()); }
    let at = u32at(d, 16)?;
    let tag = u32at(d, at)? as u32;
    let n = u32at(d, at + 4)?;
    if n > 100_000 { return Err("script string table is damaged".into()); }
    let base = at + 8 + 4 * n;
    let mut strings = Vec::with_capacity(n);
    for i in 0..n {
        let s = base + u32at(d, at + 8 + 4 * i)?;
        let len = d.get(s..).ok_or("script string table is damaged")?.iter().position(|&b| b == 0).ok_or("script string table is damaged")?;
        strings.push(d[s..s + len].to_vec());
    }
    Ok(Table { at, tag, strings })
}

/// A new script with these strings. The table stays in its place (what is left of it is cleared); when it gets longer, the
/// sections behind it move on: every place in a section counts from the section's own start, only the header names them.
pub fn write(d: &[u8], t: &Table, strings: &[Vec<u8>]) -> Vec<u8> {
    let mut tab = Vec::new();
    tab.extend_from_slice(&t.tag.to_le_bytes());
    tab.extend_from_slice(&(strings.len() as u32).to_le_bytes());
    let mut off = 0u32;
    for s in strings { tab.extend_from_slice(&off.to_le_bytes()); off += s.len() as u32 + 1; }
    for s in strings { tab.extend_from_slice(s); tab.push(0); }
    // the place of the old table: up to the next section that starts after it (or the end of the file)
    let next = (0..6).filter_map(|k| u32at(d, 8 + 4 * k).ok()).filter(|&o| o > t.at).min().unwrap_or(d.len());
    let room = next - t.at;
    let grow = if tab.len() <= room { 0 } else { tab.len().div_ceil(4) * 4 - room };
    tab.resize(room + grow, 0);
    let mut o = [&d[..t.at], &tab, &d[next..]].concat();
    if grow > 0 {
        for k in 0..6 {
            if let Ok(p) = u32at(d, 8 + 4 * k) { if p > t.at { o[8 + 4 * k..12 + 4 * k].copy_from_slice(&((p + grow) as u32).to_le_bytes()); } }
        }
    }
    o
}

/// A Windows-1252 byte as a character (the 5 unused codes stay as their Latin-1 control characters).
pub fn cp1252_char(b: u8) -> char {
    let c = match b { 0x80..=0x9F => CP1252[b as usize - 0x80], _ => 0 };
    char::from_u32(if c != 0 { c as u32 } else { b as u32 }).unwrap()
}

/// One string as a line of text: Windows-1252 to Unicode; `\` and bytes that are no character become `\\` / `\xNN`.
pub fn to_line(s: &[u8]) -> String {
    let mut o = String::new();
    for &b in s {
        let c = match b { 0x80..=0x9F => CP1252[b as usize - 0x80], _ => b as u16 };
        if b == b'\\' { o.push_str("\\\\"); }
        else if b < 0x20 || b == 0x7F || c == 0 { o.push_str(&format!("\\x{b:02X}")); }
        else { o.push(char::from_u32(c as u32).unwrap()); }
    }
    o
}

pub fn from_line(l: &str) -> Result<Vec<u8>, String> {
    let mut o = Vec::new();
    let mut it = l.chars().peekable();
    while let Some(c) = it.next() {
        if c == '\\' {
            match it.next() {
                Some('\\') => o.push(b'\\'),
                Some('x') => {
                    let h: String = it.by_ref().take(2).collect();
                    o.push(u8::from_str_radix(&h, 16).map_err(|_| format!("\\x needs two hex digits (\\x{h})"))?);
                }
                other => return Err(format!("unknown escape \\{}", other.map(String::from).unwrap_or_default())),
            }
            continue;
        }
        let u = c as u32;
        let b = if u < 0x80 || (0xA0..=0xFF).contains(&u) { u as u8 }
                else if let Some(i) = CP1252.iter().position(|&x| x as u32 == u && x != 0) { 0x80 + i as u8 }
                else { return Err(format!("the character '{c}' (U+{u:04X}) is not in the game's character set (Windows-1252)")); };
        if b == 0 { return Err("a string cannot hold the 0 character".into()); }
        o.push(b);
    }
    Ok(o)
}

/// Developer notes and debug texts in the scripts (Japanese, Shift-JIS: a kana lead byte 0x82 / 0x83 and its second byte), left
/// out of the text file. The same 2757 strings in every language; real game text never has these pairs.
pub fn is_note(s: &[u8]) -> bool {
    s.is_empty() || s.starts_with(b"#") || s.starts_with(b"===") || s.windows(2).any(|w| (w[0] == 0x82 || w[0] == 0x83) && w[1] >= 0x40 && w[1] <= 0xFC)
}

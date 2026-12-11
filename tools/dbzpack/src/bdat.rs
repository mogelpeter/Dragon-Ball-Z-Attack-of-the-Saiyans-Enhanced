//! The battle database `btl/bdat/<lang>/bdat.bin`: enemies, bosses, players, items, skills and the battle / menu texts, as 35
//! tables (docs/ANALYSIS.md). File: `u32 count`, `u32 size`, `u32 offset[count]`, then the tables, each padded to 16 bytes.
//! Table (`BDAT`): u16 at +6 start of the names, +8 record size, +10 start of the records, +12 record count, +14 hash table,
//! +16 hash buckets; field descriptors from +0x20 (u8 1, u8 type, u16 offset in the record) up to the names; the names are the
//! table's name and per field `u16 descriptor, u16 hash link, name` (padded to 2). Records are packed (no alignment), strings
//! are u16 offsets (from the table's start) into a pool after the records. The game loads the whole file to 0x02200000 and keeps
//! it there; the next fixed buffer starts at 0x02220000, so a file may grow to 128 KiB.

use std::collections::HashMap;

pub const MAX_SIZE: usize = 0x20000;

#[derive(Clone, Copy, PartialEq)]
pub enum Kind { None, U8, U16, U32, I8, I16, I32, Str }

pub struct Field { pub name: String, pub kind: Kind, pub at: usize, desc: usize }

pub struct Table {
    pub name: String,
    pub head: Vec<u8>,        // the table up to its records (header, descriptors, names, hash table)
    pub rec_size: usize,
    pub fields: Vec<Field>,
    pub rows: Vec<Vec<Value>>, // per record, one value per field of kind != None
}

#[derive(Clone, PartialEq, Debug)]
pub enum Value { Int(i64), Str(Vec<u8>) }

fn u16at(d: &[u8], o: usize) -> Result<usize, String> {
    Ok(u16::from_le_bytes(d.get(o..o + 2).ok_or("table is cut short")?.try_into().unwrap()) as usize)
}
fn u32at(d: &[u8], o: usize) -> Result<usize, String> {
    Ok(u32::from_le_bytes(d.get(o..o + 4).ok_or("file is cut short")?.try_into().unwrap()) as usize)
}
fn cstr(d: &[u8], o: usize) -> Result<&[u8], String> {
    let s = d.get(o..).ok_or("table is damaged")?;
    Ok(&s[..s.iter().position(|&b| b == 0).ok_or("table is damaged")?])
}

impl Kind {
    fn from(t: u8) -> Result<Kind, String> {
        Ok(match t { 0 => Kind::None, 1 => Kind::U8, 2 => Kind::U16, 3 => Kind::U32, 4 => Kind::I8, 5 => Kind::I16, 6 => Kind::I32,
                     7 => Kind::Str, _ => return Err(format!("unknown field type {t}")) })
    }
    fn size(self) -> usize { match self { Kind::None => 0, Kind::U8 | Kind::I8 => 1, Kind::U16 | Kind::I16 | Kind::Str => 2, _ => 4 } }
    pub fn range(self) -> (i64, i64) {
        match self {
            Kind::U8 => (0, 0xFF), Kind::U16 => (0, 0xFFFF), Kind::U32 => (0, 0xFFFF_FFFF),
            Kind::I8 => (-0x80, 0x7F), Kind::I16 => (-0x8000, 0x7FFF), Kind::I32 => (-0x8000_0000, 0x7FFF_FFFF), _ => (0, 0),
        }
    }
}

fn read_table(b: &[u8]) -> Result<Table, String> {
    if b.len() < 0x20 || &b[..4] != b"BDAT" { return Err("not a BDAT table".into()); }
    let (names, rs, recs, cnt) = (u16at(b, 6)?, u16at(b, 8)?, u16at(b, 10)?, u16at(b, 12)?);
    if names < 0x20 || recs < names || recs + rs * cnt > b.len() { return Err("table header is damaged".into()); }
    let mut descs = HashMap::new();
    for o in (0x20..names).step_by(4) { descs.insert(o, (Kind::from(b[o + 1])?, u16at(b, o + 2)?)); }
    let tname = cstr(b, names)?;
    let mut p = names + tname.len() + 1;
    let mut fields = Vec::new();
    while fields.len() < descs.len() {
        let d = u16at(b, p)?;
        let n = cstr(b, p + 4)?;
        p += 4 + n.len() + 1;
        p += p & 1;
        let &(kind, at) = descs.get(&d).ok_or("field names are damaged")?;
        if at + kind.size() > rs { return Err("a field lies outside its record".into()); }
        fields.push(Field { name: String::from_utf8_lossy(n).into_owned(), kind, at, desc: d });
    }
    fields.sort_by_key(|f| f.desc);
    let mut rows = Vec::with_capacity(cnt);
    for r in 0..cnt {
        let rec = &b[recs + r * rs..recs + (r + 1) * rs];
        let mut row = Vec::new();
        for f in &fields {
            let s = &rec[f.at..];
            row.push(match f.kind {
                Kind::None => continue,
                Kind::U8 => Value::Int(s[0] as i64),
                Kind::I8 => Value::Int(s[0] as i8 as i64),
                Kind::U16 => Value::Int(u16::from_le_bytes([s[0], s[1]]) as i64),
                Kind::I16 => Value::Int(i16::from_le_bytes([s[0], s[1]]) as i64),
                Kind::U32 => Value::Int(u32::from_le_bytes(s[..4].try_into().unwrap()) as i64),
                Kind::I32 => Value::Int(i32::from_le_bytes(s[..4].try_into().unwrap()) as i64),
                Kind::Str => Value::Str(cstr(b, u16::from_le_bytes([s[0], s[1]]) as usize)?.to_vec()),
            });
        }
        rows.push(row);
    }
    Ok(Table { name: String::from_utf8_lossy(tname).into_owned(), head: b[..recs].to_vec(), rec_size: rs, fields, rows })
}

pub fn read(d: &[u8]) -> Result<Vec<Table>, String> {
    let n = u32at(d, 0)?;
    if n == 0 || n > 1000 || u32at(d, 4)? != d.len() { return Err("not the game's battle database (bdat.bin)".into()); }
    let offs: Vec<usize> = (0..n).map(|i| u32at(d, 8 + 4 * i)).collect::<Result<_, _>>()?;
    let mut v = Vec::new();
    for i in 0..n {
        let end = if i + 1 < n { offs[i + 1] } else { d.len() };
        if offs[i] > end || end > d.len() { return Err("table list is damaged".into()); }
        v.push(read_table(&d[offs[i]..end]).map_err(|e| format!("table {i}: {e}"))?);
    }
    Ok(v)
}

fn write_table(t: &Table) -> Result<Vec<u8>, String> {
    let mut o = t.head.clone();
    o[12..14].copy_from_slice(&(t.rows.len() as u16).to_le_bytes());
    let recs = o.len();
    o.resize(recs + t.rec_size * t.rows.len(), 0);
    let mut pool = Vec::new();
    let pool_at = o.len();
    for (r, row) in t.rows.iter().enumerate() {
        let mut vals = row.iter();
        for f in t.fields.iter().filter(|f| f.kind != Kind::None) {
            let at = recs + r * t.rec_size + f.at;
            match (f.kind, vals.next().unwrap()) {
                (Kind::Str, Value::Str(s)) => {
                    let off = pool_at + pool.len();
                    if off > 0xFFFF { return Err(format!("[{}]: the texts of this table are too long (64 KiB at most)", t.name)); }
                    o[at..at + 2].copy_from_slice(&(off as u16).to_le_bytes());
                    pool.extend_from_slice(s); pool.push(0);
                }
                (k, Value::Int(v)) => {
                    let bytes = (*v as u32).to_le_bytes();
                    o[at..at + k.size()].copy_from_slice(&bytes[..k.size()]);
                }
                _ => return Err(format!("[{}] {}: wrong kind of value", t.name, f.name)),
            }
        }
    }
    o.extend_from_slice(&pool);
    while o.len() % 16 != 0 { o.push(0); }
    Ok(o)
}

pub fn write(tables: &[Table]) -> Result<Vec<u8>, String> {
    let n = tables.len();
    let mut o = vec![0u8; 8 + 4 * n];
    o[..4].copy_from_slice(&(n as u32).to_le_bytes());
    for (i, t) in tables.iter().enumerate() {
        let at = o.len() as u32;
        o[8 + 4 * i..12 + 4 * i].copy_from_slice(&at.to_le_bytes());
        o.extend(write_table(t)?);
    }
    let len = o.len() as u32;
    o[4..8].copy_from_slice(&len.to_le_bytes());
    Ok(o)
}
